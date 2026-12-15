// OpenWare DirectStats — unit tests for the squarified treemap layout.
// SPDX-License-Identifier: MIT
#include "treemap.h"

#include <QtTest>

using namespace ow;

class TestTreemap : public QObject {
    Q_OBJECT

private slots:
    void areasAreProportional()
    {
        TreeNode dir;
        dir.isDir = true;
        for (quint64 sz : { quint64(4000), quint64(3000), quint64(2000), quint64(1000) }) {
            auto *f = new TreeNode;
            f->isDir = false;
            f->size = sz;
            f->parent = &dir;
            dir.children.append(f);
            dir.size += sz;
        }

        QList<QPair<const TreeNode *, QRectF>> out;
        buildTreemap(&dir, QRectF(0, 0, 1000, 1000), &out);
        QCOMPARE(out.size(), 4);

        // Each child's area ∝ its size (total = 10000, canvas = 1e6 → factor 100).
        for (const auto &pair : out) {
            const double area = pair.second.width() * pair.second.height();
            const double expected = pair.first->size * 100.0;
            QVERIFY2(std::abs(area - expected) < expected * 0.02,
                     qPrintable(QStringLiteral("node size %1, area %2 (expected %3)")
                                    .arg(pair.first->size).arg(area).arg(expected)));
        }
    }

    void rectanglesFitInBounds()
    {
        TreeNode dir;
        dir.isDir = true;
        for (quint64 sz : { quint64(5000), quint64(2500), quint64(2500) }) {
            auto *f = new TreeNode;
            f->isDir = false;
            f->size = sz;
            f->parent = &dir;
            dir.children.append(f);
            dir.size += sz;
        }
        const QRectF bounds(0, 0, 800, 600);
        QList<QPair<const TreeNode *, QRectF>> out;
        buildTreemap(&dir, bounds, &out);
        QCOMPARE(out.size(), 3);
        for (const auto &pair : out)
            QVERIFY(bounds.contains(pair.second));

        // No overlaps: sample a grid of points, exactly one leaf per point.
        for (int gx = 5; gx < 800; gx += 40) {
            for (int gy = 5; gy < 600; gy += 40) {
                int count = 0;
                for (const auto &pair : out)
                    if (pair.second.contains(QPointF(gx, gy)))
                        ++count;
                QVERIFY2(count <= 1, qPrintable(QStringLiteral("overlap at %1,%2").arg(gx).arg(gy)));
            }
        }
    }

    void extremeWeights()
    {
        // One dominant file plus many small ones must not crash or overlap.
        TreeNode dir;
        dir.isDir = true;
        auto *big = new TreeNode;
        big->isDir = false;
        big->size = 1'000'000;
        big->parent = &dir;
        dir.children.append(big);
        dir.size += big->size;
        for (int i = 0; i < 50; ++i) {
            auto *f = new TreeNode;
            f->isDir = false;
            f->size = 1'000;
            f->parent = &dir;
            dir.children.append(f);
            dir.size += f->size;
        }
        QList<QPair<const TreeNode *, QRectF>> out;
        buildTreemap(&dir, QRectF(0, 0, 640, 480), &out);
        QCOMPARE(out.size(), 51);
    }

    void emptyAndZero()
    {
        TreeNode dir;
        dir.isDir = true;
        QList<QPair<const TreeNode *, QRectF>> out;
        buildTreemap(&dir, QRectF(0, 0, 100, 100), &out);
        QVERIFY(out.isEmpty());

        // Zero-size child is skipped.
        auto *z = new TreeNode;
        z->isDir = false;
        z->size = 0;
        z->parent = &dir;
        dir.children.append(z);
        buildTreemap(&dir, QRectF(0, 0, 100, 100), &out);
        QVERIFY(out.isEmpty());
    }
};

QTEST_MAIN(TestTreemap)
#include "test_treemap.moc"
