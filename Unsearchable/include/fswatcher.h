// OpenWare Unsearchable — inotify-based filesystem watcher.
// SPDX-License-Identifier: MIT
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QSocketNotifier>

namespace ow {

// Watches indexed directories with inotify and reports changes. If the queue
// overflows (IN_Q_OVERFLOW) it reports rescanNeeded instead of pretending
// nothing happened. Falls back gracefully when inotify watches are exhausted
// (reports watchFailed).
class FsWatcher : public QObject {
    Q_OBJECT
public:
    explicit FsWatcher(QObject *parent = nullptr);
    ~FsWatcher() override;

    bool isActive() const;
    int watchCount() const { return watchPaths_.size(); }

    // Adds/removes watches. Safe to call repeatedly; no-ops when already set.
    bool addWatch(const QString &dirPath);
    void removeWatch(const QString &dirPath);
    void removeWatchPrefix(const QString &dirPath);
    void clear();

signals:
    void fileCreated(const QString &path, bool isDir);
    void fileDeleted(const QString &path, bool wasDir);
    void fileModified(const QString &path);
    void fileMoved(const QString &fromPath, const QString &toPath, bool isDir);
    void rescanNeeded();                 // queue overflow — full reindex advised
    void watchLimitReached();            // ENOSPC — fallback scanning advised

private slots:
    void processEvents(int fd);

private:
    int fd_ = -1;
    QSocketNotifier *notifier_ = nullptr;
    QHash<int, QString> watchPaths_;     // wd → dir path
    QSet<QString> watchedPaths_;
    QHash<quint32, QString> movedFromByCookie_; // inotify cookie → moved-from path
    QHash<quint32, bool> movedFromIsDirByCookie_;
};

} // namespace ow
