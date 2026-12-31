// OpenWare Unsearchable — filesystem indexer implementation.
// SPDX-License-Identifier: MIT
#include "indexer.h"

#include "database.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QThread>

#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>

namespace ow {

const QStringList &Indexer::alwaysExcluded()
{
    static const QStringList paths = {
        QStringLiteral("/proc"), QStringLiteral("/sys"), QStringLiteral("/dev"),
        QStringLiteral("/run"), QStringLiteral("/tmp"), QStringLiteral("/var/tmp"),
        QStringLiteral("/boot/efi"),
        // Snap/Flatpak/mount noise: exclude squashed read-only image mounts.
        QStringLiteral("/snap"),
    };
    return paths;
}

QStringList Indexer::effectiveExcludes(const QStringList &roots,
                                       const QStringList &userExcludes)
{
    QStringList always = alwaysExcluded();
    for (const QString &rootRaw : roots) {
        // Normalise the root while keeping "/" itself intact.
        QString root = rootRaw;
        while (root.size() > 1 && root.endsWith(QLatin1Char('/')))
            root.chop(1);
        if (root.isEmpty())
            continue;
        always.erase(std::remove_if(always.begin(), always.end(),
                                    [&root](const QString &ex) {
                                        // Keep built-in exclusions inside a
                                        // root (including root "/"), but drop
                                        // them when the root itself is at or
                                        // below an excluded path.
                                        return root == ex
                                            || root.startsWith(ex + QLatin1Char('/'));
                                    }),
                     always.end());
    }
    return always + userExcludes;
}

Indexer::Indexer(const QString &indexPath, QObject *parent)
    : QObject(parent)
    , indexPath_(indexPath)
{
}

Indexer::~Indexer()
{
    requestCancel();
    if (thread_) {
        thread_->wait();
        delete thread_;
    }
}

bool Indexer::startScan(const QStringList &roots, const QStringList &excludes, bool fullRebuild)
{
    if (running_.load())
        return false;
    cancel_.store(false);
    running_.store(true);

    if (thread_) {
        thread_->wait();
        delete thread_;
    }
    thread_ = QThread::create([this, roots, excludes, fullRebuild]() {
        run(roots, excludes, fullRebuild);
    });
    thread_->start();
    return true;
}

bool Indexer::shouldExclude(const QString &path, const QStringList &excludes) const
{
    // `excludes` is expected to be the effective list (built-in system paths
    // adjusted for the scan roots, plus user exclusions).
    for (const QString &ex : excludes) {
        if (path == ex || path.startsWith(ex + QLatin1Char('/')))
            return true;
    }
    return false;
}

void Indexer::run(QStringList roots, QStringList excludes, bool fullRebuild)
{
    // Own database connection for this thread. Connection names must be
    // unique per thread; reusing a name created elsewhere triggers Qt
    // thread-affinity errors.
    const QString connName = QStringLiteral("indexer-%1")
                                 .arg(qlonglong(reinterpret_cast<qintptr>(QThread::currentThread())));
    bool ok = false;
    QString error;
    quint64 total = 0;
    bool cancelled = false;
    {
        QSqlDatabase db = Database::openConnection(indexPath_, connName);
        Database index(db);
        if (index.createSchema(&error)) {
            const QStringList excludesFull = effectiveExcludes(roots, excludes)
                + QStringList{ indexPath_, indexPath_ + QStringLiteral("-wal"),
                               indexPath_ + QStringLiteral("-shm") };

            // Existing entries for verification mode (path → entry).
            QHash<QString, IndexEntry> existing;
            if (!fullRebuild) {
                std::vector<IndexEntry> old;
                if (index.loadAll(&old, &error)) {
                    existing.reserve(old.size() * 2);
                    for (auto &e : old)
                        existing.insert(e.path, std::move(e));
                }
            }

            std::vector<IndexEntry> walked; // everything found on disk
            quint64 count = 0;

            // Walk each root.
            for (const QString &rootRaw : roots) {
                if (cancel_.load())
                    break;
                QString root = rootRaw;
                while (root.size() > 1 && root.endsWith(QLatin1Char('/')))
                    root.chop(1);
                if (root.isEmpty() || !QFileInfo(root).isDir())
                    continue;
                walkDir(root, excludesFull, fullRebuild ? nullptr : &existing, &walked, &count);
            }

            if (cancel_.load()) {
                cancelled = true;
            } else if (fullRebuild) {
                ok = index.replaceAll(walked, &error); // owns its transaction
                if (ok) {
                    total = static_cast<quint64>(walked.size());
                    error.clear();
                } else if (error.isEmpty()) {
                    error = db.lastError().text();
                }
            } else {
                // Incremental: delete stale rows, upsert new/changed rows only.
                QSet<QString> walkedPaths;
                walkedPaths.reserve(walked.size() * 2);
                std::vector<IndexEntry> changed;
                changed.reserve(walked.size() / 8);
                for (const IndexEntry &e : walked) {
                    walkedPaths.insert(e.path);
                    auto it = existing.constFind(e.path);
                    if (it == existing.constEnd() || it->size != e.size
                        || it->mtime != e.mtime || it->isDir != e.isDir)
                        changed.push_back(e);
                }
                std::vector<QString> removed;
                for (auto it = existing.constBegin(); it != existing.constEnd(); ++it)
                    if (!walkedPaths.contains(it.key()))
                        removed.push_back(it.key());

                ok = true;
                db.transaction();
                for (const QString &p : removed) {
                    if (!index.removePath(p, &error)) {
                        ok = false;
                        break;
                    }
                }
                if (ok && !changed.empty())
                    ok = index.upsertBatch(changed, &error);
                if (ok)
                    ok = db.commit();
                else
                    db.rollback();
                if (ok) {
                    total = static_cast<quint64>(walked.size());
                    error.clear();
                } else if (error.isEmpty()) {
                    error = db.lastError().text();
                }
            }
        }
    }
    // Drop this thread's connection now that nothing references it.
    QSqlDatabase::removeDatabase(connName);
    running_.store(false);
    emit finished(ok, error, total, cancelled);
}

void Indexer::walkDir(const QString &dirPath, const QStringList &excludes,
                      const QHash<QString, IndexEntry> *existing,
                      std::vector<IndexEntry> *out, quint64 *count)
{
    if (cancel_.load())
        return;

    DIR *dir = ::opendir(dirPath.toUtf8().constData());
    if (!dir) {
        // Inaccessible: skip silently (directory entry, if indexed, will be
        // pruned by the caller in verify mode; in full mode it was never added).
        return;
    }

    // Record the directory itself.
    struct stat dst{};
    if (::lstat(dirPath.toUtf8().constData(), &dst) == 0) {
        IndexEntry e;
        e.path = dirPath;
        e.isDir = true;
        e.mtime = dst.st_mtime;
        e.size = 0;
        *count += 1;
        if ((*count & 0x3FF) == 0)
            emit progress(dirPath, *count);
        out->push_back(std::move(e));
        emit directoryAdded(dirPath);
    }

    QByteArray bytes = dirPath.toUtf8();
    struct dirent *entry;
    while ((entry = ::readdir(dir)) != nullptr) {
        if (cancel_.load()) {
            ::closedir(dir);
            return;
        }
        const QString name = QString::fromLocal8Bit(entry->d_name);
        if (name == QLatin1String(".") || name == QLatin1String(".."))
            continue;
        const QString childPath = (dirPath.endsWith(QLatin1Char('/'))
                                       ? dirPath
                                       : dirPath + QLatin1Char('/'))
            + name;
        if (shouldExclude(childPath, excludes))
            continue;

        struct stat st{};
        if (::lstat(childPath.toUtf8().constData(), &st) != 0)
            continue;

        if (S_ISDIR(st.st_mode)) {
            walkDir(childPath, excludes, existing, out, count);
        } else if (S_ISREG(st.st_mode)) {
            IndexEntry e;
            e.path = childPath;
            e.isDir = false;
            e.mtime = st.st_mtime;
            e.size = static_cast<quint64>(st.st_blocks) * 512 > 0
                ? static_cast<quint64>(st.st_blocks) * 512
                : static_cast<quint64>(st.st_size);
            *count += 1;
            if ((*count & 0xFFF) == 0)
                emit progress(childPath, *count);
            out->push_back(std::move(e));
        }
        // Symlinks/devices/etc.: skip (do not follow links).
    }
    ::closedir(dir);
}

} // namespace ow
