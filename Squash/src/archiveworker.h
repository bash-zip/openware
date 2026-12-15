// OpenWare Squash — background worker for archive operations.
// SPDX-License-Identifier: MIT
#pragma once

#include "archivelib.h"

#include <QList>
#include <QObject>
#include <QString>

#include <atomic>

namespace ow {

class ArchiveWorker : public QObject {
    Q_OBJECT
public:
    enum class Mode { Create, Extract, List };

    ArchiveWorker(Mode mode, const CreateOptions &createOptions,
                  const QString &archivePath, const QString &destDir)
        : mode_(mode), options_(createOptions), archivePath_(archivePath), destDir_(destDir)
    {
    }

    void requestCancel() { cancel_.store(true); }

public slots:
    void run()
    {
        bool ok = false;
        QString error;
        switch (mode_) {
        case Mode::Create:
            ok = ArchiveLib::createArchive(options_, progressFn(), &cancel_, &error);
            break;
        case Mode::Extract:
            ok = ArchiveLib::extractArchive(archivePath_, destDir_, progressFn(), &cancel_, &error);
            break;
        case Mode::List: {
            QList<ArchiveEntryInfo> entries;
            ok = ArchiveLib::listArchive(archivePath_, &entries, &cancel_, &error);
            if (ok)
                emit listingReady(entries);
            break;
        }
        }
        emit finished(ok, error);
    }

signals:
    void progress(const ow::ProgressInfo &info);
    void listingReady(const QList<ow::ArchiveEntryInfo> &entries);
    void finished(bool ok, const QString &error);

private:
    ProgressFn progressFn()
    {
        return [this](const ProgressInfo &info) {
            if (cancel_.load())
                cancelled_.store(true);
            emit progress(info);
        };
    }

    Mode mode_;
    CreateOptions options_;
    QString archivePath_;
    QString destDir_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> cancelled_{false};
};

} // namespace ow
