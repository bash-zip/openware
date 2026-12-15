// OpenWare DirectStats — directory scanner implementation.
// SPDX-License-Identifier: MIT
#include "scanner.h"

#include <QDir>
#include <QFile>
#include <QThread>
#include <QTimer>

#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <cstring>

namespace ow {

const QStringList &Scanner::virtualFsTypes()
{
    static const QStringList types = {
        QStringLiteral("procfs"), QStringLiteral("proc"),
        QStringLiteral("sysfs"), QStringLiteral("devtmpfs"), QStringLiteral("devfs"),
        QStringLiteral("tmpfs"), QStringLiteral("ramfs"), QStringLiteral("squashfs"),
        QStringLiteral("cgroup"), QStringLiteral("cgroup2"), QStringLiteral("debugfs"),
        QStringLiteral("tracefs"), QStringLiteral("securityfs"), QStringLiteral("pstore"),
        QStringLiteral("bpf"), QStringLiteral("configfs"), QStringLiteral("fusectl"),
        QStringLiteral("autofs"), QStringLiteral("mqueue"), QStringLiteral("hugetlbfs"),
        QStringLiteral("nsfs"),
    };
    return types;
}

const QStringList &Scanner::defaultExcludedPaths()
{
    static const QStringList paths = {
        QStringLiteral("/proc"), QStringLiteral("/sys"), QStringLiteral("/dev"),
        QStringLiteral("/run"), QStringLiteral("/boot/efi"),
    };
    return paths;
}

Scanner::Scanner(QObject *parent)
    : QObject(parent)
{
}

Scanner::~Scanner()
{
    requestCancel();
    if (thread_) {
        thread_->wait();
        delete thread_;
    }
}

bool Scanner::start(const ScanOptions &options)
{
    if (running_.load())
        return false;
    options_ = options;
    excludePaths_ = defaultExcludedPaths() + options.excludePaths;
    cancel_.store(false);
    running_.store(true);

    if (thread_) {
        thread_->wait();
        delete thread_;
    }
    thread_ = QThread::create([this]() { run(options_); });
    thread_->start();
    return true;
}

bool Scanner::shouldExclude(const QString &path) const
{
    for (const QString &ex : excludePaths_) {
        if (path == ex || path.startsWith(ex + QLatin1Char('/')))
            return true;
    }
    return false;
}

void Scanner::run(ScanOptions options)
{
    const QString rootPath = QDir::cleanPath(options.rootPath);
    struct statvfs vfs{};
    quint64 freeBytes = 0;
    if (::statvfs(rootPath.toUtf8().constData(), &vfs) == 0)
        freeBytes = static_cast<quint64>(vfs.f_bavail) * vfs.f_frsize;

    struct stat rootStat{};
    if (::lstat(rootPath.toUtf8().constData(), &rootStat) != 0) {
        running_.store(false);
        emit scanFailed(QObject::tr("Cannot access %1: %2")
                            .arg(rootPath, QString::fromLocal8Bit(strerror(errno))));
        return;
    }

    auto *root = new TreeNode;
    root->name = rootPath == QStringLiteral("/") ? QStringLiteral("/") : QFileInfo(rootPath).fileName();
    root->fullPath = rootPath;
    root->isDir = S_ISDIR(rootStat.st_mode);
    root->mtime = rootStat.st_mtime;
    rootDev_ = rootStat.st_dev;

    quint64 scannedFiles = 0;
    scanDirectory(root, rootStat.st_dev, &scannedFiles);

    running_.store(false);
    emit scanFinished(root, freeBytes, scannedFiles);
}

void Scanner::scanDirectory(TreeNode *dirNode, dev_t parentDev, quint64 *scannedFiles)
{
    DIR *dir = ::opendir(dirNode->fullPath.toUtf8().constData());
    if (!dir) {
        dirNode->addErrors(1);
        return;
    }

    QByteArray pathBytes = dirNode->fullPath.toUtf8();
    struct dirent *entry;
    while ((entry = ::readdir(dir)) != nullptr) {
        if (cancel_.load()) {
            ::closedir(dir);
            return;
        }
        const QString name = QString::fromLocal8Bit(entry->d_name);
        if (name == QLatin1String(".") || name == QLatin1String(".."))
            continue;

        const QString childPath = dirNode->fullPath + (dirNode->fullPath == QStringLiteral("/")
                                                          ? QString() : QStringLiteral("/")) + name;
        if (shouldExclude(childPath))
            continue;

        struct stat st{};
        if (::lstat(childPath.toUtf8().constData(), &st) != 0) {
            dirNode->addErrors(1);
            continue;
        }

        if (S_ISDIR(st.st_mode)) {
            auto *child = new TreeNode;
            child->name = name;
            child->fullPath = childPath;
            child->parent = dirNode;
            child->isDir = true;
            child->mtime = st.st_mtime;
            dirNode->children.append(child);
            dirNode->addDirs(1);

            const bool crossFs = (st.st_dev != parentDev);
            if (crossFs && options_.stayOnFilesystem) {
                child->isMountPoint = true;
            } else {
                scanDirectory(child, st.st_dev, scannedFiles);
            }
            if ((*scannedFiles & 0x3FF) == 0)
                emit progressChanged(childPath);
            ++*scannedFiles;
        } else if (S_ISREG(st.st_mode)) {
            auto *child = new TreeNode;
            child->name = name;
            child->fullPath = childPath;
            child->parent = dirNode;
            child->isDir = false;
            child->mtime = st.st_mtime;
            // Prefer real disk usage; fall back to apparent size.
            const quint64 blocks = static_cast<quint64>(st.st_blocks) * 512;
            child->size = blocks > 0 ? blocks : static_cast<quint64>(st.st_size);
            child->extension = fileExtension(name);
            dirNode->children.append(child);
            dirNode->addSize(child->size);
            dirNode->addFiles(1);
            ++*scannedFiles;
            if ((*scannedFiles & 0xFFF) == 0)
                emit progressChanged(childPath);
        } else {
            // Devices, sockets, fifos, symlinks: shown but counted as 0 bytes.
            auto *child = new TreeNode;
            child->name = name;
            child->fullPath = childPath;
            child->parent = dirNode;
            child->isDir = false;
            child->mtime = st.st_mtime;
            dirNode->children.append(child);
        }
    }
    ::closedir(dir);
}

} // namespace ow
