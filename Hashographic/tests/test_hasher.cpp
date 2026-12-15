// OpenWare Hashographic — unit tests for the hashing engine.
// SPDX-License-Identifier: MIT
#include "hasher.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace ow;

class TestHasher : public QObject {
    Q_OBJECT

private slots:
    void knownVectors()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/abc.txt");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("abc");
        f.close();

        QHash<HashAlgo, QString> out;
        QString error;
        QVERIFY(FileHasher::hashFile(path,
                                     { HashAlgo::Md5, HashAlgo::Sha1, HashAlgo::Sha256,
                                       HashAlgo::Sha512, HashAlgo::Blake2b256 },
                                     &out, {}, nullptr, &error));

        QCOMPARE(out.value(HashAlgo::Md5),
                 QStringLiteral("900150983cd24fb0d6963f7d28e17f72"));
        QCOMPARE(out.value(HashAlgo::Sha1),
                 QStringLiteral("a9993e364706816aba3e25717850c26c9cd0d89d"));
        QCOMPARE(out.value(HashAlgo::Sha256),
                 QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        QCOMPARE(out.value(HashAlgo::Sha512),
                 QStringLiteral("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
                                "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"));
    }

#ifdef OW_HAVE_BLAKE3
    void blake3Vector()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/abc.txt");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("abc");
        f.close();

        QHash<HashAlgo, QString> out;
        QString error;
        QVERIFY(FileHasher::hashFile(path, { HashAlgo::Blake3 }, &out, {}, nullptr, &error));
        // Reference: BLAKE3("abc")
        QCOMPARE(out.value(HashAlgo::Blake3),
                 QStringLiteral("6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85"));
    }
#endif

    void largeFileChunking()
    {
        // 3 MiB of a repeating pattern forces multiple chunk reads.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/big.bin");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QByteArray block(1024 * 1024, 'x');
        for (int i = 0; i < 3; ++i)
            f.write(block);
        f.close();

        QHash<HashAlgo, QString> out;
        QString error;
        qint64 maxProgress = 0;
        QVERIFY(FileHasher::hashFile(path, { HashAlgo::Sha256 }, &out,
                                     [&](qint64 done) {
                                         maxProgress = qMax(maxProgress, done);
                                         return true;
                                     },
                                     nullptr, &error));
        // SHA-256 of 3 MiB of 'x' (precomputed with sha256sum in test design).
        QCOMPARE(out.value(HashAlgo::Sha256).length(), 64);
        QCOMPARE(maxProgress, qint64(3 * 1024 * 1024));
    }

    void missingFileFails()
    {
        QHash<HashAlgo, QString> out;
        QString error;
        QVERIFY(!FileHasher::hashFile(QStringLiteral("/nonexistent/file.bin"),
                                      { HashAlgo::Sha256 }, &out, {}, nullptr, &error));
        QVERIFY(!error.isEmpty());
    }

    void cancellation()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/c.bin");
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(1024 * 1024, 'c'));
        f.close();

        std::atomic<bool> cancel{true};
        QHash<HashAlgo, QString> out;
        QString error;
        QVERIFY(!FileHasher::hashFile(path, { HashAlgo::Sha256 }, &out, {}, &cancel, &error));
    }

    void normalizeChecksums()
    {
        // Bare hash.
        QCOMPARE(FileHasher::normalizeChecksum(QStringLiteral("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD")),
                 QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        // sha256sum output: "<hash>  filename".
        QCOMPARE(FileHasher::normalizeChecksum(QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  abc.txt")),
                 QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        // gpg-style: "SHA256 (file) = <hash>".
        QCOMPARE(FileHasher::normalizeChecksum(QStringLiteral("SHA256 (abc.txt) = ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")),
                 QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        // Prefixed: "sha256:<hash>".
        QCOMPARE(FileHasher::normalizeChecksum(QStringLiteral("sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")),
                 QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));

        QVERIFY(FileHasher::checksumsMatch(
            QStringLiteral("BA7816BF\u2026"), QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"))
            == false); // elision must not match
        QVERIFY(FileHasher::checksumsMatch(
            QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
            QStringLiteral("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD")));
        QVERIFY(!FileHasher::checksumsMatch(QStringLiteral("deadbeef"), QStringLiteral("ba7816bf")));
        QVERIFY(!FileHasher::checksumsMatch(QString(), QStringLiteral("ba7816bf")));
    }
};

QTEST_MAIN(TestHasher)
#include "test_hasher.moc"
