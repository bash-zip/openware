// OpenWare Imager — background worker for image writing.
// SPDX-License-Identifier: MIT
#pragma once

#include "imager.h"

#include <QObject>
#include <QString>

#include <atomic>

namespace ow {

class WriteWorker : public QObject {
    Q_OBJECT
public:
    WriteWorker(const QString &source, const QString &device, bool verify)
        : source_(source), device_(device), verify_(verify)
    {
    }

    void requestCancel() { cancel_.store(true); }

public slots:
    void run()
    {
        WriteResult result;
        QString error;
        const bool ok = writeImage(source_, device_, verify_,
                                   [this](qint64 done, qint64 total, int phase) {
                                       emit progress(done, total, phase);
                                   },
                                   &cancel_, &result, &error);
        emit finished(ok, error, result);
    }

signals:
    void progress(qint64 bytesDone, qint64 bytesTotal, int phase);
    void finished(bool ok, const QString &error, const ow::WriteResult &result);

private:
    QString source_;
    QString device_;
    bool verify_;
    std::atomic<bool> cancel_{false};
};

} // namespace ow
