// OpenWare DirectStats — unit tests for shared helpers.
// SPDX-License-Identifier: MIT
#include "nodes.h"

#include <QtTest>

using namespace ow;

class TestNodes : public QObject {
    Q_OBJECT

private slots:
    void formatSizeTests()
    {
        QCOMPARE(formatSize(0), QStringLiteral("0 B"));
        QCOMPARE(formatSize(512), QStringLiteral("512 B"));
        QCOMPARE(formatSize(1024), QStringLiteral("1.00 KB"));
        QCOMPARE(formatSize(1536), QStringLiteral("1.50 KB"));
        QCOMPARE(formatSize(1024ull * 1024), QStringLiteral("1.00 MB"));
        QCOMPARE(formatSize(1024ull * 1024 * 1024), QStringLiteral("1.00 GB"));
        // Large values stay readable.
        QVERIFY(formatSize(1024ull * 1024 * 1024 * 1024 * 3).contains(QLatin1String("TB")));
    }

    void extensionTests()
    {
        QCOMPARE(fileExtension(QStringLiteral("photo.JPG")), QStringLiteral("jpg"));
        QCOMPARE(fileExtension(QStringLiteral("archive.tar.gz")), QStringLiteral("tar.gz"));
        QCOMPARE(fileExtension(QStringLiteral("noext")), QString());
        QCOMPARE(fileExtension(QStringLiteral(".bashrc")), QString());
        QCOMPARE(fileExtension(QStringLiteral("ends.")), QString());
        QCOMPARE(fileExtension(QStringLiteral("a.b.c")), QStringLiteral("c"));
    }

    void colourStability()
    {
        // Same extension always maps to the same colour.
        const QColor a = colorForExtension(QStringLiteral("mp4"));
        const QColor b = colorForExtension(QStringLiteral("mp4"));
        QCOMPARE(a, b);
        // Different extensions map differently (probabilistically certain).
        QVERIFY(colorForExtension(QStringLiteral("mp4")) != colorForExtension(QStringLiteral("txt")));
        // Categories are deterministic.
        QCOMPARE(categoryForExtension(QStringLiteral("mp4")), QStringLiteral("Video"));
        QCOMPARE(categoryForExtension(QStringLiteral("zip")), QStringLiteral("Archives"));
        QCOMPARE(categoryForExtension(QString()), QStringLiteral("(no extension)"));
    }

    void sizeAccumulation()
    {
        TreeNode root;
        root.name = QStringLiteral("root");
        root.isDir = true;

        auto *dirA = new TreeNode;
        dirA->name = QStringLiteral("a");
        dirA->isDir = true;
        dirA->parent = &root;
        root.children.append(dirA);

        auto *f1 = new TreeNode;
        f1->name = QStringLiteral("f1.bin");
        f1->isDir = false;
        f1->size = 100;
        f1->parent = dirA;
        dirA->children.append(f1);

        dirA->addSize(f1->size);
        dirA->addFiles(1);
        root.addDirs(1);

        QCOMPARE(dirA->size, quint64(100));
        QCOMPARE(root.size, quint64(100));
        QCOMPARE(root.fileCount, quint64(1));
        QCOMPARE(root.dirCount, quint64(1));

        // walk visits pre-order.
        int visited = 0;
        root.walk([&visited](const TreeNode *) { ++visited; });
        QCOMPARE(visited, 3);
    }
};

QTEST_MAIN(TestNodes)
#include "test_nodes.moc"
