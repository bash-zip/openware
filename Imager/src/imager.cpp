// OpenWare Imager — device enumeration, streaming decompression, image writing.
// SPDX-License-Identifier: MIT
#include "imager.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

#include <QCryptographicHash>

#include <algorithm>

#include <zlib.h>
#include <lzma.h>
#ifdef OW_HAVE_ZSTD
#include <zstd.h>
#endif

#include <fcntl.h>
#include <unistd.h>

#include <cstring>

namespace ow {

// ---- Device enumeration ---------------------------------------------------

QList<BlockDevice> enumerateDevices()
{
    static const QRegularExpression skip(QStringLiteral("^(loop|zram|ram|md|dm-|sr|fd)"));
    QList<BlockDevice> devices;
    QDir blockDir(QStringLiteral("/sys/block"));
    for (const QString &name : blockDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (skip.match(name).hasMatch())
            continue;
        BlockDevice dev;
        dev.name = name;
        dev.devNode = QStringLiteral("/dev/") + name;

        QFile sizeFile(blockDir.filePath(name) + QStringLiteral("/size"));
        if (sizeFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            bool ok = false;
            const qint64 sectors = sizeFile.readAll().trimmed().toLongLong(&ok);
            if (ok)
                dev.sizeBytes = sectors * 512;
        }
        QFile remFile(blockDir.filePath(name) + QStringLiteral("/removable"));
        if (remFile.open(QIODevice::ReadOnly | QIODevice::Text))
            dev.removable = remFile.readAll().trimmed() == QStringLiteral("1");
        QFile modelFile(blockDir.filePath(name) + QStringLiteral("/device/model"));
        if (modelFile.open(QIODevice::ReadOnly | QIODevice::Text))
            dev.model = QString::fromLocal8Bit(modelFile.readAll()).simplified();

        devices.append(dev);
    }
    std::sort(devices.begin(), devices.end(), [](const BlockDevice &a, const BlockDevice &b) {
        if (a.removable != b.removable)
            return a.removable > b.removable;
        return a.name < b.name;
    });
    return devices;
}

// ---- Streaming decompression -----------------------------------------------

Compression compressionForFile(const QString &path)
{
    const QString lower = path.toLower();
    if (lower.endsWith(QStringLiteral(".gz")) || lower.endsWith(QStringLiteral(".img.gz")))
        return Compression::Gzip;
    if (lower.endsWith(QStringLiteral(".xz")))
        return Compression::Xz;
    if (lower.endsWith(QStringLiteral(".zst")))
        return Compression::Zstd;
    return Compression::None;
}

class DecompressStream::Impl {
public:
    QFile file;
    Compression comp = Compression::None;
    QString error;

    // zlib
    z_stream zs = {};
    bool zsInited = false;
    // lzma
    lzma_stream ls = LZMA_STREAM_INIT;
    bool lsInited = false;
    // zstd
#ifdef OW_HAVE_ZSTD
    ZSTD_DCtx *zctx = nullptr;
#endif
    QByteArray out;      // pending decompressed bytes
    QByteArray in;       // pending compressed input
    bool eof = false;

    ~Impl()
    {
        cleanup();
    }

    void cleanup()
    {
        if (zsInited) {
            inflateEnd(&zs);
            zsInited = false;
        }
        if (lsInited) {
            lzma_end(&ls);
            lsInited = false;
        }
#ifdef OW_HAVE_ZSTD
        if (zctx) {
            ZSTD_freeDCtx(zctx);
            zctx = nullptr;
        }
#endif
    }
};

DecompressStream::DecompressStream()
    : d_(new Impl)
{
}

DecompressStream::~DecompressStream()
{
    delete d_;
}

bool DecompressStream::open(const QString &path, Compression comp, QString *error)
{
    d_->comp = comp;
    d_->file.setFileName(path);
    if (!d_->file.open(QIODevice::ReadOnly)) {
        if (error) *error = d_->file.errorString();
        return false;
    }
    d_->in.reserve(1024 * 1024);
    switch (comp) {
    case Compression::None:
        break;
    case Compression::Gzip: {
        // +32: try gzip and zlib headers; +64 for width hints.
        if (inflateInit2(&d_->zs, 15 + 32) != Z_OK) {
            if (error) *error = QStringLiteral("zlib init failed");
            return false;
        }
        d_->zsInited = true;
        break;
    }
    case Compression::Xz: {
        if (lzma_stream_decoder(&d_->ls, UINT64_MAX, 0) != LZMA_OK) {
            if (error) *error = QStringLiteral("xz init failed");
            return false;
        }
        d_->lsInited = true;
        break;
    }
    case Compression::Zstd:
#ifdef OW_HAVE_ZSTD
        d_->zctx = ZSTD_createDCtx();
        if (!d_->zctx) {
            if (error) *error = QStringLiteral("zstd init failed");
            return false;
        }
#else
        if (error) *error = QStringLiteral("zstd support is not compiled in");
        return false;
#endif
        break;
    }
    return true;
}

qint64 DecompressStream::read(char *buffer, qint64 maxSize)
{
    if (d_->comp == Compression::None)
        return d_->file.read(buffer, maxSize);

    while (d_->out.isEmpty() && !d_->eof) {
        if (d_->in.isEmpty()) {
            d_->in = d_->file.read(1024 * 1024);
            if (d_->in.isEmpty()) {
                d_->eof = true;
                break;
            }
        }
        const QByteArray input = std::move(d_->in);
        d_->in.clear();
        QByteArray produced;
        produced.resize(int(maxSize));

        if (d_->comp == Compression::Gzip) {
            d_->zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
            d_->zs.avail_in = uInt(input.size());
            d_->zs.next_out = reinterpret_cast<Bytef *>(produced.data());
            d_->zs.avail_out = uInt(produced.size());
            const int r = inflate(&d_->zs, Z_NO_FLUSH);
            if (r != Z_OK && r != Z_STREAM_END) {
                error_ = QStringLiteral("gzip data is corrupt (zlib error %1)").arg(r);
                return -1;
            }
            if (r == Z_STREAM_END)
                d_->eof = true;
            d_->out = produced.left(produced.size() - int(d_->zs.avail_out));
            // Keep unconsumed input for the next round.
            if (d_->zs.avail_in > 0)
                d_->in = QByteArray(input.right(int(d_->zs.avail_in)));
        } else if (d_->comp == Compression::Xz) {
            d_->ls.next_in = reinterpret_cast<const uint8_t *>(input.constData());
            d_->ls.avail_in = size_t(input.size());
            d_->ls.next_out = reinterpret_cast<uint8_t *>(produced.data());
            d_->ls.avail_out = size_t(produced.size());
            const lzma_ret r = lzma_code(&d_->ls, LZMA_RUN);
            if (r != LZMA_OK && r != LZMA_STREAM_END) {
                error_ = QStringLiteral("xz data is corrupt (liblzma error %1)").arg(int(r));
                return -1;
            }
            if (r == LZMA_STREAM_END)
                d_->eof = true;
            d_->out = produced.left(produced.size() - int(d_->ls.avail_out));
            if (d_->ls.avail_in > 0)
                d_->in = QByteArray(input.right(int(d_->ls.avail_in)));
        }
#ifdef OW_HAVE_ZSTD
        else if (d_->comp == Compression::Zstd) {
            ZSTD_inBuffer zin = { input.constData(), size_t(input.size()), 0 };
            ZSTD_outBuffer zout = { produced.data(), size_t(produced.size()), 0 };
            const size_t r = ZSTD_decompressStream(d_->zctx, &zout, &zin);
            if (ZSTD_isError(r)) {
                error_ = QStringLiteral("zstd data is corrupt: %1")
                             .arg(QString::fromLatin1(ZSTD_getErrorName(r)));
                return -1;
            }
            if (zin.pos >= zin.size && d_->file.atEnd())
                d_->eof = true;
            d_->out = produced.left(int(zout.pos));
            if (zin.pos < zin.size)
                d_->in = QByteArray(input.mid(int(zin.pos)));
        }
#endif
    }

    const qint64 n = qBound<qint64>(0, qint64(d_->out.size()), maxSize);
    memcpy(buffer, d_->out.constData(), size_t(n));
    d_->out.remove(0, int(n));
    return n;
}

void DecompressStream::close()
{
    d_->cleanup();
    if (d_->file.isOpen())
        d_->file.close();
    d_->out.clear();
    d_->in.clear();
    d_->eof = false;
}

qint64 DecompressStream::uncompressedTotal() const
{
    if (d_->comp != Compression::Gzip)
        return -1;
    // gzip trailer: last 4 bytes of the file hold the uncompressed size mod 2^32.
    QFile &f = d_->file;
    const qint64 pos = f.pos();
    if (!f.seek(f.size() - 4))
        return -1;
    quint32 size = 0;
    if (f.read(reinterpret_cast<char *>(&size), 4) != 4)
        return -1;
    f.seek(pos);
    return qint64(size);
}

// ---- Image writing ----------------------------------------------------------

namespace {

bool hashAndWrite(DecompressStream &src, int devFd, const QString &devNode,
                  QCryptographicHash *hash, WriteProgressFn onProgress, CancelFlag *cancel,
                  QString *error, qint64 *bytesWritten)
{
    constexpr qint64 kChunk = 1024 * 1024;
    QByteArray chunk(int(kChunk), Qt::Uninitialized);
    qint64 done = 0;
    const qint64 total = src.uncompressedTotal();

    for (;;) {
        if (cancel && cancel->load()) {
            if (error) *error = QStringLiteral("cancelled");
            return false;
        }
        const qint64 n = src.read(chunk.data(), kChunk);
        if (n < 0) {
            if (error) *error = QStringLiteral("Reading source failed: %1").arg(src.errorString());
            return false;
        }
        if (n == 0)
            break;
        hash->addData(chunk.constData(), size_t(n));

        qint64 written = 0;
        while (written < n) {
            const ssize_t w = ::write(devFd, chunk.constData() + written, size_t(n - written));
            if (w < 0) {
                if (errno == EACCES || errno == EROFS)
                    *error = QStringLiteral("Permission denied writing to %1 — administrator rights are required.").arg(devNode);
                else
                    *error = QStringLiteral("Write to %1 failed: %2")
                                 .arg(devNode, QString::fromLocal8Bit(strerror(errno)));
                return false;
            }
            written += w;
        }
        done += n;
        if (onProgress)
            onProgress(done, total, 0);
    }
    if (::fsync(devFd) != 0) {
        if (error) *error = QStringLiteral("Sync %1 failed: %2")
                                .arg(devNode, QString::fromLocal8Bit(strerror(errno)));
        return false;
    }
    if (bytesWritten)
        *bytesWritten = done;
    if (onProgress)
        onProgress(done, total, 1);
    return true;
}

} // namespace

bool writeImage(const QString &sourcePath, const QString &devNode, bool verify,
                WriteProgressFn onProgress, CancelFlag *cancel,
                WriteResult *result, QString *error)
{
    DecompressStream src;
    if (!src.open(sourcePath, compressionForFile(sourcePath), error))
        return false;

    const int devFd = ::open(devNode.toLocal8Bit().constData(), O_WRONLY);
    if (devFd < 0) {
        if (errno == EACCES)
            *error = QStringLiteral("Permission denied opening %1 — administrator rights are required.").arg(devNode);
        else
            *error = QStringLiteral("Cannot open %1: %2")
                         .arg(devNode, QString::fromLocal8Bit(strerror(errno)));
        return false;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 written = 0;
    const bool ok = hashAndWrite(src, devFd, devNode, &hash, onProgress, cancel, error, &written);
    ::close(devFd);
    if (!ok)
        return false;
    if (result)
        result->sourceSha256 = QString::fromLatin1(hash.result().toHex());

    if (verify) {
        QFile dev(devNode);
        if (!dev.open(QIODevice::ReadOnly)) {
            *error = QStringLiteral("Cannot reopen %1 for verification: %2").arg(devNode, dev.errorString());
            return false;
        }
        QCryptographicHash vhash(QCryptographicHash::Sha256);
        constexpr qint64 kChunk = 1024 * 1024;
        QByteArray chunk(int(kChunk), Qt::Uninitialized);
        qint64 done = 0;
        // Only hash the bytes we actually wrote: the device is usually larger
        // than the image and its trailing content is not part of the image.
        while (done < written) {
            if (cancel && cancel->load()) {
                if (error) *error = QStringLiteral("cancelled");
                return false;
            }
            const qint64 want = qMin(kChunk, written - done);
            const qint64 n = dev.read(chunk.data(), want);
            if (n < 0) {
                if (error) *error = QStringLiteral("Verification read failed: %1").arg(dev.errorString());
                return false;
            }
            if (n == 0) {
                if (error)
                    *error = QStringLiteral("Verification read failed: the device ended after %1 of %2 bytes.")
                                 .arg(done).arg(written);
                return false;
            }
            vhash.addData(chunk.constData(), size_t(n));
            done += n;
            if (onProgress)
                onProgress(done, written, 2);
        }
        dev.close();
        if (result)
            result->deviceSha256 = QString::fromLatin1(vhash.result().toHex());
        if (result && result->deviceSha256 != result->sourceSha256) {
            if (error) *error = QStringLiteral("Verification FAILED: the device content does not match the image.");
            return false;
        }
    }
    return true;
}

} // namespace ow
