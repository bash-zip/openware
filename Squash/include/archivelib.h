// OpenWare Squash — libarchive wrapper: list, create, extract.
// SPDX-License-Identifier: MIT
#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace ow {

// Output formats we can CREATE. Extraction is format-agnostic (libarchive
// auto-detects), including formats we cannot create (rar, lzip, compress.Z,
// brotli, snappy...).
struct SquashFormat {
    QString id;          // internal id, e.g. "tar.gz"
    QString name;        // display name
    QString extension;   // ".tar.gz"
    bool canCreate;
};

const QList<SquashFormat> &formats();
const SquashFormat *formatById(const QString &id);

struct ArchiveEntryInfo {
    QString path;    // path inside the archive
    quint64 size = 0;
    bool isDir = false;
    QDateTime mtime;
};

struct CreateOptions {
    QStringList paths;      // files and/or folders to store
    QString outputPath;
    QString formatId;
    int level = 6;          // 1..9 where the filter supports it
};

struct ProgressInfo {
    qint64 bytesDone = 0;
    qint64 bytesTotal = 0;  // -1 when unknown
    QString currentPath;
};

using ProgressFn = std::function<void(const ProgressInfo &)>;
using CancelFn = std::atomic<bool>;

class ArchiveLib {
public:
    // Sum of file sizes (recursively for folders) — used for progress totals.
    static qint64 measurePaths(const QStringList &paths, qint64 *fileCount = nullptr);

    // Streams all paths into a new archive. Returns false on error/cancel.
    static bool createArchive(const CreateOptions &options, ProgressFn onProgress,
                              CancelFn *cancel, QString *error);

    // Lists contents without extracting. Returns false on error.
    static bool listArchive(const QString &archivePath, QList<ArchiveEntryInfo> *out,
                            CancelFn *cancel, QString *error);

    // Extracts into destDir (created if needed). Unsafe entry paths
    // (absolute or containing "..") are skipped. Returns false on error/cancel.
    static bool extractArchive(const QString &archivePath, const QString &destDir,
                               ProgressFn onProgress, CancelFn *cancel, QString *error);
};

} // namespace ow
