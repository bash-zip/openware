// OpenWare Unsearchable — unit tests for SQLite persistence.
// SPDX-License-Identifier: MIT
#include "database.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace ow;

class TestDatabase : public QObject {
    Q_OBJECT

private slots:
    void roundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/index.sqlite");

        {
            QSqlDatabase db = Database::openConnection(path, QStringLiteral("t1"));
            Database index(db);
            QString error;
            QVERIFY2(index.createSchema(&error), qPrintable(error));

            std::vector<IndexEntry> entries;
            IndexEntry a;
            a.path = QStringLiteral("/home/u/a.txt");
            a.size = 123;
            a.mtime = 1700000000;
            a.isDir = false;
            entries.push_back(a);
            IndexEntry d;
            d.path = QStringLiteral("/home/u/docs");
            d.isDir = true;
            d.mtime = 1700000050;
            entries.push_back(d);
            QVERIFY(index.replaceAll(entries, &error));
        }
        {
            QSqlDatabase db = Database::openConnection(path, QStringLiteral("t2"));
            Database index(db);
            QString error;
            std::vector<IndexEntry> loaded;
            QVERIFY(index.loadAll(&loaded, &error));
            QCOMPARE(loaded.size(), size_t(2));
            QCOMPARE(loaded[0].path, QStringLiteral("/home/u/a.txt"));
            QCOMPARE(loaded[0].size, quint64(123));
            QCOMPARE(loaded[0].mtime, qint64(1700000000));
            QCOMPARE(loaded[1].isDir, true);
        }
    }

    void incrementalUpdates()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/index.sqlite");
        QSqlDatabase db = Database::openConnection(path, QStringLiteral("t3"));
        Database index(db);
        QString error;
        QVERIFY2(index.createSchema(&error), qPrintable(error));

        IndexEntry e;
        e.path = QStringLiteral("/x/file.bin");
        e.size = 10;
        QVERIFY(index.upsert(e, &error));
        e.size = 20;
        QVERIFY(index.upsert(e, &error));

        std::vector<IndexEntry> loaded;
        QVERIFY(index.loadAll(&loaded, &error));
        QCOMPARE(loaded.size(), size_t(1));
        QCOMPARE(loaded[0].size, quint64(20));

        QVERIFY(index.removePath(QStringLiteral("/x/file.bin"), &error));
        QVERIFY(index.loadAll(&loaded, &error));
        QVERIFY(loaded.empty());
    }

    void prefixRemoval()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/index.sqlite");
        QSqlDatabase db = Database::openConnection(path, QStringLiteral("t4"));
        Database index(db);
        QString error;
        QVERIFY2(index.createSchema(&error), qPrintable(error));

        for (const char *p : { "/x/a", "/x/sub/b", "/x/sub/deep/c", "/y/d" }) {
            IndexEntry e;
            e.path = QString::fromLatin1(p);
            QVERIFY(index.upsert(e, &error));
        }
        QVERIFY(index.removePrefix(QStringLiteral("/x/sub"), &error));
        std::vector<IndexEntry> loaded;
        QVERIFY(index.loadAll(&loaded, &error));
        QCOMPARE(loaded.size(), size_t(2));
    }

    void configPersistence()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/index.sqlite");

        const QStringList roots = { QStringLiteral("/home/u"), QStringLiteral("/data") };
        const QStringList excludes = { QStringLiteral("/home/u/.cache") };
        {
            QSqlDatabase db = Database::openConnection(path, QStringLiteral("t5"));
            Database index(db);
            QString error;
            QVERIFY2(index.createSchema(&error), qPrintable(error));
            QVERIFY(index.saveConfig(roots, excludes, &error));
        }
        {
            QSqlDatabase db = Database::openConnection(path, QStringLiteral("t6"));
            Database index(db);
            QString error;
            QStringList r, x;
            QVERIFY(index.loadConfig(&r, &x, &error));
            QCOMPARE(r, roots);
            QCOMPARE(x, excludes);
        }
    }
};

QTEST_MAIN(TestDatabase)
#include "test_database.moc"
