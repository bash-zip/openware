// OpenWare Unsearchable — unit tests for the indexer.
// SPDX-License-Identifier: MIT
#include "database.h"
#include "indexer.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ow;

class TestIndexer : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qRegisterMetaType<ow::IndexEntry>("ow::IndexEntry");
    }

    void fullScanThenIncremental()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        const QString dbPath = root + QStringLiteral("/index.sqlite");

        QDir().mkpath(root + QStringLiteral("/sub/deep"));
        QFile f1(root + QStringLiteral("/a.txt"));
        QVERIFY(f1.open(QIODevice::WriteOnly));
        f1.write(QByteArray(1000, 'a'));
        f1.close();
        QFile f2(root + QStringLiteral("/sub/b.png"));
        QVERIFY(f2.open(QIODevice::WriteOnly));
        f2.write(QByteArray(2000, 'b'));
        f2.close();
        QFile f3(root + QStringLiteral("/sub/deep/c.dat"));
        QVERIFY(f3.open(QIODevice::WriteOnly));
        f3.write(QByteArray(4000, 'c'));
        f3.close();

        // Full scan.
        {
            QSqlDatabase db = Database::openConnection(dbPath, QStringLiteral("i1"));
            Database index(db);
            QVERIFY2(index.createSchema(), "createSchema failed");
            QVERIFY(index.saveConfig(QStringList{ root }, QStringList()));

            Indexer indexer(dbPath);
            QSignalSpy spy(&indexer, &Indexer::finished);
            QVERIFY(indexer.startScan(QStringList{ root }, QStringList(), true));
            QVERIFY(spy.wait(30000));
            QCOMPARE(spy.count(), 1);
            auto args = spy.takeFirst();
            QVERIFY(args.at(0).toBool());

            std::vector<IndexEntry> entries;
            QVERIFY(index.loadAll(&entries));
            // 3 dirs (root, sub, sub/deep) + 3 files
            QCOMPARE(entries.size(), size_t(6));
        }

        // Incremental scan: modify one file, delete another, add a new one.
        {
            QFile f2(root + QStringLiteral("/sub/b.png"));
            QVERIFY(f2.open(QIODevice::WriteOnly));
            f2.write(QByteArray(9000, 'x'));
            f2.close();
            QFile::remove(root + QStringLiteral("/a.txt"));
            QFile f4(root + QStringLiteral("/sub/new.md"));
            QVERIFY(f4.open(QIODevice::WriteOnly));
            f4.write(QByteArray(10, 'n'));
            f4.close();

            QSqlDatabase db = Database::openConnection(dbPath, QStringLiteral("i2"));
            Database index(db);

            Indexer indexer(dbPath);
            QSignalSpy spy(&indexer, &Indexer::finished);
            QVERIFY(indexer.startScan(QStringList{ root }, QStringList(), false));
            QVERIFY(spy.wait(30000));
            auto args = spy.takeFirst();
            QVERIFY(args.at(0).toBool());

            std::vector<IndexEntry> entries;
            QVERIFY(index.loadAll(&entries));
            QCOMPARE(entries.size(), size_t(6)); // -1 deleted, +1 added

            bool sawDeleted = false, sawNew = false;
            quint64 pngSize = 0;
            for (const IndexEntry &e : entries) {
                if (e.path == root + QStringLiteral("/a.txt"))
                    sawDeleted = true;
                if (e.path == root + QStringLiteral("/sub/new.md"))
                    sawNew = true;
                if (e.path == root + QStringLiteral("/sub/b.png"))
                    pngSize = e.size;
            }
            QVERIFY(!sawDeleted);
            QVERIFY(sawNew);
            QVERIFY(pngSize >= 9000);
        }
    }

    void excludedPathsNotIndexed()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        QDir().mkpath(root + QStringLiteral("/secret"));
        QDir().mkpath(root + QStringLiteral("/visible"));
        QFile hidden(root + QStringLiteral("/secret/hidden.txt"));
        QVERIFY(hidden.open(QIODevice::WriteOnly));
        hidden.close();
        QFile ok(root + QStringLiteral("/visible/ok.txt"));
        QVERIFY(ok.open(QIODevice::WriteOnly));
        ok.close();

        const QString dbPath = root + QStringLiteral("/index.sqlite");
        QSqlDatabase db = Database::openConnection(dbPath, QStringLiteral("i3"));
        Database index(db);
        QVERIFY2(index.createSchema(), "createSchema failed");

        Indexer indexer(dbPath);
        QSignalSpy spy(&indexer, &Indexer::finished);
        QVERIFY(indexer.startScan(QStringList{ root },
                                  QStringList{ root + QStringLiteral("/secret") }, true));
        QVERIFY(spy.wait(30000));

        std::vector<IndexEntry> entries;
        QVERIFY(index.loadAll(&entries));
        for (const IndexEntry &e : entries)
            QVERIFY2(!e.path.contains(QLatin1String("hidden")),
                     qPrintable(QStringLiteral("excluded path indexed: %1").arg(e.path)));
        QVERIFY(entries.size() >= 3); // root, visible, ok.txt
    }

    void cancellationStopsScan()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.path() + QStringLiteral("/index.sqlite");
        QSqlDatabase db = Database::openConnection(dbPath, QStringLiteral("i4"));
        Database index(db);
        QVERIFY2(index.createSchema(), "createSchema failed");

        Indexer indexer(dbPath);
        QSignalSpy spy(&indexer, &Indexer::finished);
        QVERIFY(indexer.startScan(QStringList{ QStringLiteral("/") }, QStringList(), true));
        indexer.requestCancel();
        QVERIFY(spy.wait(30000));
        auto args = spy.takeFirst();
        QVERIFY(!args.at(0).toBool()); // not ok: cancelled
        QCOMPARE(args.at(3).toBool(), true);
    }
};

QTEST_MAIN(TestIndexer)
#include "test_indexer.moc"
