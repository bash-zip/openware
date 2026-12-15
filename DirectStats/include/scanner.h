// OpenWare DirectStats — directory scanner.
// SPDX-License-Identifier: MIT
#pragma once

#include "nodes.h"

#include <QAtomicInt>
#include <QObject>
#include <QStringList>
#include <QThread>

#include <atomic>

class QProcessEnvironment;

namespace ow {

struct ScanOptions {
    QString rootPath;
    // Paths (or path prefixes) to skip, e.g. "/proc", "/tmp/cache".
    QStringList excludePaths;
    // Do not descend into mount points (stay on one filesystem).
    bool stayOnFilesystem = true;
};

// Scans a directory tree on a worker thread. Emits:
//   scanFinished(TreeNode* root, quint64 freeBytes)  (root owned by receiver)
//   scanFailed(QString message)
//   progressChanged(QString currentPath)
// Cancel with requestCancel().
class Scanner : public QObject {
    Q_OBJECT
public:
    explicit Scanner(QObject *parent = nullptr);
    ~Scanner() override;

    bool start(const ScanOptions &options);
    void requestCancel() { cancel_.store(true); }
    bool isRunning() const { return running_.load(); }

    // Virtual/pseudo filesystem types never scanned by default when scanning "/".
    static const QStringList &virtualFsTypes();
    // Default top-level system paths never scanned.
    static const QStringList &defaultExcludedPaths();

signals:
    void scanFinished(ow::TreeNode *root, quint64 freeBytes, quint64 scannedFiles);
    void scanFailed(const QString &message);
    void progressChanged(const QString &currentPath);

private:
    void run(ScanOptions options);
    bool shouldExclude(const QString &path) const;
    void scanDirectory(TreeNode *dirNode, dev_t parentDev, quint64 *scannedFiles);

    ScanOptions options_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> running_{false};
    QThread *thread_ = nullptr;
    QStringList excludePaths_;
    dev_t rootDev_ = 0;
};

} // namespace ow
