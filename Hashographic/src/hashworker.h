// OpenWare Hashographic — worker that hashes queued files off the UI thread.
// SPDX-License-Identifier: MIT
#pragma once

#include "hasher.h"

#include <QHash>
#include <QObject>
#include <QStringList>

#include <atomic>

namespace ow {

class HashWorker : public QObject {
    Q_OBJECT
public:
    explicit HashWorker(const QStringList &files, const QList<HashAlgo> &algos)
        : files_(files), algos_(algos)
    {
    }

    void requestCancel() { cancel_.store(true); }

public slots:
    void run()
    {
        for (const QString &path : files_) {
            if (cancel_.load()) {
                emit allDone(false, QStringLiteral("cancelled"));
                return;
            }
            QHash<HashAlgo, QString> hashes;
            QString error;
            const bool ok = FileHasher::hashFile(
                path, algos_, &hashes,
                [this, &path](qint64 done) {
                    emit progress(path, done);
                    return !cancel_.load();
                },
                &cancel_, &error);
            if (!ok) {
                emit allDone(false, error);
                return;
            }
            emit fileDone(path, hashes);
        }
        emit allDone(true, QString());
    }

signals:
    void fileDone(const QString &path, const QHash<ow::HashAlgo, QString> &hashes);
    void progress(const QString &path, qint64 bytesDone);
    void allDone(bool ok, const QString &error);

private:
    QStringList files_;
    QList<HashAlgo> algos_;
    std::atomic<bool> cancel_{false};
};

} // namespace ow
