// OpenWare Imager — unit tests for decompression and device enumeration.
// SPDX-License-Identifier: MIT
#include "imager.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <zlib.h>
#include <lzma.h>
#ifdef OW_HAVE_ZSTD
#include <zstd.h>
#endif

using namespace ow;

class TestImager : public QObject {
    Q_OBJECT

private slots:
    void deviceEnumeration()
    {
        const QList<BlockDevice> devices = enumerateDevices();
        // On any Linux host (including CI containers) enumeration must
        // succeed without crashing; loop/zram/ram must be filtered.
        for (const BlockDevice &dev : devices) {
            QVERIFY(!dev.name.startsWith(QLatin1String("loop")));
            QVERIFY(!dev.name.startsWith(QLatin1String("zram")));
            QVERIFY(!dev.name.startsWith(QLatin1String("ram")));
            QVERIFY(dev.devNode.startsWith(QStringLiteral("/dev/")));
            QVERIFY(dev.sizeBytes >= 0);
        }
        // Sort order: removable devices first.
        bool seenNonRemovable = false;
        for (const BlockDevice &dev : devices) {
            if (!dev.removable)
                seenNonRemovable = true;
            else
                QVERIFY(!seenNonRemovable);
        }
    }

    void compressionDetection()
    {
        QCOMPARE(compressionForFile(QStringLiteral("/tmp/os.img")), Compression::None);
        QCOMPARE(compressionForFile(QStringLiteral("/tmp/os.img.gz")), Compression::Gzip);
        QCOMPARE(compressionForFile(QStringLiteral("/tmp/OS.IMG.GZ")), Compression::Gzip);
        QCOMPARE(compressionForFile(QStringLiteral("/tmp/os.img.xz")), Compression::Xz);
        QCOMPARE(compressionForFile(QStringLiteral("/tmp/os.img.zst")), Compression::Zstd);
    }

    void plainRoundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray payload = makePayload(3 * 1024 * 1024);
        const QString path = dir.path() + QStringLiteral("/plain.img");
        QVERIFY(writeFile(path, payload));

        DecompressStream s;
        QString error;
        QVERIFY(s.open(path, Compression::None, &error));
        const QByteArray out = readAll(s, 1024 * 1024);
        QCOMPARE(out, payload);
    }

    void gzipRoundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray payload = makePayload(3 * 1024 * 1024 + 17);
        const QString path = dir.path() + QStringLiteral("/img.gz");
        QVERIFY(writeFile(path, gzipCompress(payload)));

        DecompressStream s;
        QString error;
        QVERIFY(s.open(path, Compression::Gzip, &error));
        const QByteArray out = readAll(s, 1024 * 1024);
        QCOMPARE(out, payload);
        QCOMPARE(s.uncompressedTotal(), qint64(payload.size()));
    }

    void xzRoundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray payload = makePayload(2 * 1024 * 1024 + 999);
        const QString path = dir.path() + QStringLiteral("/img.xz");
        QVERIFY(writeFile(path, xzCompress(payload)));

        DecompressStream s;
        QString error;
        QVERIFY(s.open(path, Compression::Xz, &error));
        const QByteArray out = readAll(s, 1000); // awkward chunk size on purpose
        QCOMPARE(out, payload);
    }

#ifdef OW_HAVE_ZSTD
    void zstdRoundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray payload = makePayload(1024 * 1024 + 123);
        const QString path = dir.path() + QStringLiteral("/img.zst");
        QVERIFY(writeFile(path, zstdCompress(payload)));

        DecompressStream s;
        QString error;
        QVERIFY(s.open(path, Compression::Zstd, &error));
        const QByteArray out = readAll(s, 1024 * 7); // awkward chunk size on purpose
        QCOMPARE(out, payload);
    }
#endif

    void corruptGzipFails()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/bad.gz");
        QVERIFY(writeFile(path, QByteArray("this is not gzip data at all")));

        DecompressStream s;
        QString error;
        QVERIFY(s.open(path, Compression::Gzip, &error));
        char buf[1024];
        QVERIFY(s.read(buf, sizeof(buf)) < 0); // -1 expected
        QVERIFY(!s.errorString().isEmpty());
    }

    void missingSourceFails()
    {
        DecompressStream s;
        QString error;
        QVERIFY(!s.open(QStringLiteral("/nonexistent/os.img"), Compression::None, &error));
        QVERIFY(!error.isEmpty());
    }

private:
    static QByteArray makePayload(qint64 size)
    {
        // Deterministic pseudo-random-ish content (compresses somewhat).
        QByteArray data(int(size), Qt::Uninitialized);
        quint32 x = 12345;
        for (int i = 0; i < data.size(); ++i) {
            x = x * 1103515245 + 12345;
            data[i] = char((x >> 16) & 0xFF);
        }
        return data;
    }

    static bool writeFile(const QString &path, const QByteArray &data)
    {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        return f.write(data) == data.size();
    }

    static QByteArray readAll(DecompressStream &s, qint64 chunk)
    {
        QByteArray out;
        char *buf = new char[chunk];
        for (;;) {
            const qint64 n = s.read(buf, chunk);
            if (n < 0)
                break;
            if (n == 0)
                break;
            out.append(buf, int(n));
        }
        delete[] buf;
        return out;
    }

    static QByteArray gzipCompress(const QByteArray &data)
    {
        z_stream zs = {};
        // gzip wrapper: 15 window bits + 16.
        deflateInit2(&zs, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY);
        zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
        zs.avail_in = uLong(data.size());
        QByteArray out;
        out.resize(int(deflateBound(&zs, uLong(data.size()))));
        zs.next_out = reinterpret_cast<Bytef *>(out.data());
        zs.avail_out = uLong(out.size());
        if (deflate(&zs, Z_FINISH) != Z_STREAM_END) return QByteArray();
        deflateEnd(&zs);
        out.resize(int(out.size() - zs.avail_out));
        return out;
    }

    static QByteArray xzCompress(const QByteArray &data)
    {
        lzma_options_lzma opts;
        lzma_lzma_preset(&opts, 6);
        lzma_stream ls = LZMA_STREAM_INIT;
        if (lzma_easy_encoder(&ls, 6, LZMA_CHECK_CRC32) != LZMA_OK) return QByteArray();
        ls.next_in = reinterpret_cast<const uint8_t *>(data.constData());
        ls.avail_in = size_t(data.size());
        QByteArray out;
        out.resize(data.size() + data.size() / 10 + 4096);
        ls.next_out = reinterpret_cast<uint8_t *>(out.data());
        ls.avail_out = size_t(out.size());
        if (lzma_code(&ls, LZMA_FINISH) != LZMA_STREAM_END) return QByteArray();
        lzma_end(&ls);
        out.resize(int(out.size() - ls.avail_out));
        return out;
    }

#ifdef OW_HAVE_ZSTD
    static QByteArray zstdCompress(const QByteArray &data)
    {
        const size_t bound = ZSTD_compressBound(size_t(data.size()));
        QByteArray out(int(bound), Qt::Uninitialized);
        const size_t r = ZSTD_compress(out.data(), bound, data.constData(), size_t(data.size()), 3);
        if (ZSTD_isError(r))
            return QByteArray();
        out.resize(int(r));
        return out;
    }
#endif
};

QTEST_MAIN(TestImager)
#include "test_imager.moc"
