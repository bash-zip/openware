// OpenWare Imager — device enumeration, streaming decompression, image writing.
// SPDX-License-Identifier: MIT
#pragma once

#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace ow {

// ---- Device enumeration -------------------------------------------------

struct BlockDevice {
    QString name;        // "sdb"
    QString devNode;     // "/dev/sdb"
    QString model;       // may be empty
    qint64 sizeBytes = 0;
    bool removable = false;
};

// Enumerates whole disks from /sys/block, skipping loop, zram and ram
// devices and partitions. Sorted: removable first, then by name.
QList<BlockDevice> enumerateDevices();

// ---- Streaming decompression ---------------------------------------------

enum class Compression { None, Gzip, Xz, Zstd };

// Detects compression from the file extension (.gz, .xz, .zst).
Compression compressionForFile(const QString &path);

// Sequential reader that transparently decompresses gzip/xz/zstd files.
class DecompressStream {
public:
    DecompressStream();
    ~DecompressStream();

    DecompressStream(const DecompressStream &) = delete;
    DecompressStream &operator=(const DecompressStream &) = delete;

    // Returns false and sets `error` on failure.
    bool open(const QString &path, Compression comp, QString *error);
    // Returns bytes read (0 = end), or -1 on error (see errorString()).
    qint64 read(char *buffer, qint64 maxSize);
    void close();
    QString errorString() const { return error_; }
    qint64 uncompressedTotal() const; // -1 when unknown (xz/zstd without metadata)

private:
    class Impl;
    Impl *d_ = nullptr;
    QString error_;
};

// ---- Image writing --------------------------------------------------------

struct WriteResult {
    QString sourceSha256;
    QString deviceSha256; // empty when not verified
};

using WriteProgressFn = std::function<void(qint64 bytesDone, qint64 bytesTotal, int phase)>;
using CancelFlag = std::atomic<bool>;

// Writes `sourcePath` (optionally compressed) to `devNode`, then optionally
// verifies by reading the device back and hashing it. The source hash is
// computed while writing (of the decompressed content).
bool writeImage(const QString &sourcePath, const QString &devNode, bool verify,
                WriteProgressFn onProgress, CancelFlag *cancel,
                WriteResult *result, QString *error);

} // namespace ow
