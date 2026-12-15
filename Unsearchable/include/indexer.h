// OpenWare Unsearchable — filesystem indexer (worker thread).
// SPDX-License-Identifier: MIT
#pragma once

#include "entry.h"

#include <QObject>
#include <QStringList>
#include <QThread>

#include <atomic>

namespace ow {

class Database;

// Walks the configured roots and (re)builds the index. Runs on a worker
// thread; owns its own SQLite connection.
//
// Modes:
//  - Full rebuild: replaces the entire index (used on first run or manually).
//  - Verify: walks the same roots but only updates entries whose size/mtime
//    changed, adds new entries and removes deleted ones (used at startup).
//
// Excluded directories (by path prefix) are never entered.
class Indexer : public QObject {
    Q_OBJECT
public:
    explicit Indexer(const QString &indexPath, QObject *parent = nullptr);
    ~Indexer() override;

    // Starts a full or verifying scan. Only one scan may run at a time.
    bool startScan(const QStringList &roots, const QStringList &excludes, bool fullRebuild);
    void requestCancel() { cancel_.store(true); }
    bool isRunning() const { return running_.load(); }

    // Directory exclusions that always apply (virtual filesystem roots).
    // These are skipped only when they are outside the scan roots: an
    // explicitly indexed root (e.g. scanning /tmp on purpose) is honoured.
    static QStringList effectiveExcludes(const QStringList &roots,
                                         const QStringList &userExcludes);
    static const QStringList &alwaysExcluded();

signals:
    void progress(const QString &currentPath, quint64 entriesSoFar);
    void finished(bool ok, const QString &error, quint64 totalEntries, bool cancelled);
    // Emitted for every directory added to the index so the watcher can
    // attach an inotify watch (queued to the main thread).
    void directoryAdded(const QString &path);

private:
    void run(QStringList roots, QStringList excludes, bool fullRebuild);
    bool shouldExclude(const QString &path, const QStringList &excludes) const;
    void walkDir(const QString &dirPath, const QStringList &excludes,
                 const QHash<QString, IndexEntry> *existing,
                 std::vector<IndexEntry> *out, quint64 *count);

    QString indexPath_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> running_{false};
    QThread *thread_ = nullptr;
};

} // namespace ow
