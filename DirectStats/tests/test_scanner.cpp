// OpenWare DirectStats — unit tests for the scanner.
// SPDX-License-Identifier: MIT
#include "scanner.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <unistd.h>

using namespace ow;

class TestScanner : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qRegisterMetaType<ow::TreeNode *>("ow::TreeNode*");
    }

    void scanTemporaryTree()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();

        QDir().mkpath(root + QStringLiteral("/sub1/nested"));
        QDir().mkpath(root + QStringLiteral("/sub2"));
        QFile f1(root + QStringLiteral("/a.bin"));
        QVERIFY(f1.open(QIODevice::WriteOnly));
        f1.write(QByteArray(4096, 'x'));
        f1.close();
        QFile f2(root + QStringLiteral("/sub1/b.txt"));
        QVERIFY(f2.open(QIODevice::WriteOnly));
        f2.write(QByteArray(2048, 'y'));
        f2.close();
        QFile f3(root + QStringLiteral("/sub1/nested/c.mp4"));
        QVERIFY(f3.open(QIODevice::WriteOnly));
        f3.write(QByteArray(8192, 'z'));
        f3.close();

        Scanner scanner;
        QSignalSpy spy(&scanner, &Scanner::scanFinished);

        ScanOptions options;
        options.rootPath = root;
        QVERIFY(scanner.start(options));
        QVERIFY(spy.wait(10000));
        QCOMPARE(spy.count(), 1);
        TreeNode *resultRoot = spy.takeFirst().at(0).value<TreeNode *>();
        QVERIFY(resultRoot != nullptr);

        QCOMPARE(resultRoot->children.size(), 3); // sub1, sub2, a.bin
        // Root totals: three files.
        QCOMPARE(resultRoot->fileCount, quint64(3));
        QVERIFY(resultRoot->size >= 4096 + 2048 + 8192);

        // Extensions recorded.
        bool sawMp4 = false;
        resultRoot->walk([&sawMp4](const TreeNode *n) {
            if (!n->isDir && n->extension == QLatin1String("mp4"))
                sawMp4 = true;
        });
        QVERIFY(sawMp4);

        delete resultRoot;
    }

    void inaccessibleDirectoryIsSkipped()
    {
        // Running as root bypasses permission checks; skip the test then.
        if (::geteuid() == 0)
            QSKIP("Running as root; permissions are not enforced.");

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        QDir().mkpath(root + QStringLiteral("/secret/sub"));
        QFile f(root + QStringLiteral("/secret/sub/hidden.dat"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QFile::setPermissions(root + QStringLiteral("/secret"),
                              QFile::Permissions()); // no permissions

        Scanner scanner;
        QSignalSpy spy(&scanner, &Scanner::scanFinished);

        ScanOptions options;
        options.rootPath = root;
        QVERIFY(scanner.start(options));
        QVERIFY(spy.wait(10000));
        TreeNode *resultRoot = spy.takeFirst().at(0).value<TreeNode *>();
        QVERIFY(resultRoot);

        // The unreadable directory is skipped but the scan completes.
        const TreeNode *secret = nullptr;
        for (const TreeNode *c : resultRoot->children)
            if (c->name == QLatin1String("secret"))
                secret = c;
        QVERIFY(secret);
        QVERIFY(secret->errorCount > 0 || secret->fileCount == 0);

        delete resultRoot;
    }

    void excludedPathsAreSkipped()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        QDir().mkpath(root + QStringLiteral("/cache"));
        QDir().mkpath(root + QStringLiteral("/keep"));
        QFile junk(root + QStringLiteral("/cache/junk.tmp"));
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.close();
        QFile keep(root + QStringLiteral("/keep/precious.dat"));
        QVERIFY(keep.open(QIODevice::WriteOnly));
        keep.close();

        Scanner scanner;
        QSignalSpy spy(&scanner, &Scanner::scanFinished);

        ScanOptions options;
        options.rootPath = root;
        options.excludePaths = QStringList{ root + QStringLiteral("/cache") };
        QVERIFY(scanner.start(options));
        QVERIFY(spy.wait(10000));
        TreeNode *resultRoot = spy.takeFirst().at(0).value<TreeNode *>();
        QVERIFY(resultRoot);

        resultRoot->walk([&](const TreeNode *n) {
            QVERIFY2(!n->fullPath.contains(QLatin1String("junk")),
                     qPrintable(QStringLiteral("excluded path was scanned: %1").arg(n->fullPath)));
        });
        delete resultRoot;
    }
};

QTEST_MAIN(TestScanner)
#include "test_scanner.moc"
