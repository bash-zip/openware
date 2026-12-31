// OpenWare Unsearchable — inotify-based filesystem watcher implementation.
// SPDX-License-Identifier: MIT
#include "fswatcher.h"

#include <QDir>
#include <QFileInfo>

#include <cerrno>
#include <cstring>
#include <sys/inotify.h>
#include <unistd.h>

namespace ow {

namespace {
constexpr uint32_t kWatchMask = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO
    | IN_CLOSE_WRITE | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF;
constexpr size_t kEventSize = sizeof(struct inotify_event);
constexpr size_t kBufLen = 64 * 1024;
} // namespace

FsWatcher::FsWatcher(QObject *parent)
    : QObject(parent)
{
    fd_ = ::inotify_init1(IN_NONBLOCK);
    if (fd_ >= 0) {
        notifier_ = new QSocketNotifier(fd_, QSocketNotifier::Read, this);
        connect(notifier_, &QSocketNotifier::activated, this, &FsWatcher::processEvents);
    }
}

FsWatcher::~FsWatcher()
{
    clear();
    if (fd_ >= 0)
        ::close(fd_);
}

bool FsWatcher::isActive() const
{
    return fd_ >= 0;
}

bool FsWatcher::addWatch(const QString &dirPath)
{
    if (fd_ < 0 || watchedPaths_.contains(dirPath))
        return true; // nothing to do (or no inotify support)
    const int wd = ::inotify_add_watch(fd_, dirPath.toUtf8().constData(), kWatchMask);
    if (wd < 0) {
        if (errno == ENOSPC) {
            emit watchLimitReached();
        }
        return false;
    }
    watchPaths_.insert(wd, dirPath);
    watchedPaths_.insert(dirPath);
    return true;
}

void FsWatcher::removeWatch(const QString &dirPath)
{
    if (fd_ < 0)
        return;
    const int wd = watchPaths_.key(dirPath, -1);
    if (wd >= 0) {
        ::inotify_rm_watch(fd_, wd);
        watchPaths_.remove(wd);
    }
    watchedPaths_.remove(dirPath);
}

void FsWatcher::removeWatchPrefix(const QString &dirPath)
{
    if (fd_ < 0)
        return;
    const QString prefix = dirPath.endsWith(QLatin1Char('/'))
        ? dirPath
        : dirPath + QLatin1Char('/');
    for (auto it = watchPaths_.begin(); it != watchPaths_.end();) {
        if (it.value() == dirPath || it.value().startsWith(prefix)) {
            ::inotify_rm_watch(fd_, it.key());
            watchedPaths_.remove(it.value());
            it = watchPaths_.erase(it);
        } else {
            ++it;
        }
    }
}

void FsWatcher::clear()
{
    for (auto it = watchPaths_.constBegin(); it != watchPaths_.constEnd(); ++it)
        ::inotify_rm_watch(fd_, it.key());
    watchPaths_.clear();
    watchedPaths_.clear();
}

void FsWatcher::processEvents(int fd)
{
    Q_UNUSED(fd);
    alignas(8) char buf[kBufLen];
    for (;;) {
        const ssize_t n = ::read(fd_, buf, sizeof(buf));
        if (n <= 0) {
            if (n < 0 && errno == EINTR)
                continue;
            // MOVED_FROM events without a matching MOVED_TO (moved outside
            // the watched set) are deletions.
            for (auto it = movedFromByCookie_.constBegin();
                 it != movedFromByCookie_.constEnd(); ++it) {
                emit fileDeleted(it.value(),
                                 movedFromIsDirByCookie_.value(it.key(), false));
            }
            movedFromByCookie_.clear();
            movedFromIsDirByCookie_.clear();
            return;
        }
        ssize_t off = 0;
        while (off + kEventSize <= n) {
            auto *ev = reinterpret_cast<struct inotify_event *>(buf + off);
            const ssize_t step = static_cast<ssize_t>(kEventSize + ev->len);
            if (ev->mask & IN_Q_OVERFLOW) {
                movedFromByCookie_.clear();
                movedFromIsDirByCookie_.clear();
                emit rescanNeeded();
                off += step;
                continue;
            }
            if (ev->mask & IN_IGNORED) {
                const QString gone = watchPaths_.take(ev->wd);
                if (!gone.isEmpty())
                    watchedPaths_.remove(gone);
                off += step;
                continue;
            }
            const QString dirPath = watchPaths_.value(ev->wd);
            if (dirPath.isEmpty()) {
                off += step;
                continue;
            }
            const QString name = ev->len > 0 ? QString::fromLocal8Bit(ev->name) : QString();
            const QString child = name.isEmpty() ? dirPath
                                                 : (dirPath.endsWith(QLatin1Char('/'))
                                                        ? dirPath + name
                                                        : dirPath + QLatin1Char('/') + name);
            const bool isDir = (ev->mask & IN_ISDIR) != 0;
            const quint32 cookie = ev->cookie;

            if (ev->mask & IN_MOVED_FROM) {
                movedFromByCookie_.insert(cookie, child);
                movedFromIsDirByCookie_.insert(cookie, isDir);
            } else if (ev->mask & IN_MOVED_TO) {
                if (movedFromByCookie_.contains(cookie)) {
                    const QString from = movedFromByCookie_.take(cookie);
                    const bool fromIsDir = movedFromIsDirByCookie_.take(cookie);
                    emit fileMoved(from, child, isDir || fromIsDir);
                } else {
                    emit fileCreated(child, isDir);
                }
            } else if (ev->mask & IN_CREATE) {
                emit fileCreated(child, isDir);
            } else if (ev->mask & IN_DELETE) {
                emit fileDeleted(child, isDir);
            } else if (ev->mask & (IN_CLOSE_WRITE | IN_ATTRIB)) {
                if (!isDir)
                    emit fileModified(child);
            } else if (ev->mask & IN_DELETE_SELF || ev->mask & IN_MOVE_SELF) {
                // The watched directory itself disappeared.
                emit fileDeleted(dirPath, true);
                removeWatch(dirPath);
            }
            off += step;
        }
    }
}

} // namespace ow
