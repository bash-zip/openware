// OpenWare Unsearchable — unit tests for query parsing and matching.
// SPDX-License-Identifier: MIT
#include "entry.h"

#include <QtTest>

using namespace ow;

class TestQuery : public QObject {
    Q_OBJECT

private slots:
    void plainSubstrings()
    {
        Query q = Query::parse(QStringLiteral("report final"));
        QVERIFY(q.substrings.size() == 2);

        IndexEntry hit;
        hit.path = QStringLiteral("/home/u/docs/report final.pdf");
        IndexEntry miss;
        miss.path = QStringLiteral("/home/u/docs/other.pdf");

        QVERIFY(q.matches(hit));
        QVERIFY(!q.matches(miss));
    }

    void caseInsensitive()
    {
        Query q = Query::parse(QStringLiteral("REPORT"));
        IndexEntry e;
        e.path = QStringLiteral("/x/My Report.docx");
        QVERIFY(q.matches(e));
    }

    void extensionFilter()
    {
        Query q = Query::parse(QStringLiteral("ext:PNG"));
        IndexEntry hit;
        hit.path = QStringLiteral("/pics/photo.png");
        IndexEntry miss;
        miss.path = QStringLiteral("/pics/photo.jpg");
        IndexEntry noExt;
        noExt.path = QStringLiteral("/pics/README");
        QVERIFY(q.matches(hit));
        QVERIFY(!q.matches(miss));
        QVERIFY(!q.matches(noExt));
    }

    void pathFilter()
    {
        Query q = Query::parse(QStringLiteral("path:Downloads ext:zip"));
        IndexEntry hit;
        hit.path = QStringLiteral("/home/u/Downloads/backup.zip");
        IndexEntry miss;
        miss.path = QStringLiteral("/home/u/docs/backup.zip");
        QVERIFY(q.matches(hit));
        QVERIFY(!q.matches(miss));
    }

    void sizeFilters()
    {
        IndexEntry e;
        e.path = QStringLiteral("/data/big.bin");
        e.size = 150ull * 1024 * 1024; // 150 MB

        QVERIFY(Query::parse(QStringLiteral("size>100MB")).matches(e));
        QVERIFY(!Query::parse(QStringLiteral("size>200MB")).matches(e));
        QVERIFY(Query::parse(QStringLiteral("size<1GB")).matches(e));
        QVERIFY(!Query::parse(QStringLiteral("size<100MB")).matches(e));
        QVERIFY(Query::parse(QStringLiteral("size>149mb")).matches(e));

        quint64 parsed = 0;
        QVERIFY(parseSizeToken(QStringLiteral("1.5MB"), &parsed));
        QCOMPARE(parsed, quint64(1.5 * 1024 * 1024));
        QVERIFY(parseSizeToken(QStringLiteral("10"), &parsed));
        QCOMPARE(parsed, quint64(10));
        QVERIFY(parseSizeToken(QStringLiteral("2GiB"), &parsed));
        QCOMPARE(parsed, quint64(2ull * 1024 * 1024 * 1024));
        QVERIFY(!parseSizeToken(QStringLiteral("abc"), &parsed));
    }

    void dateFilters()
    {
        IndexEntry e;
        e.path = QStringLiteral("/x/a.txt");
        e.mtime = QDateTime(QDate(2026, 6, 15), QTime(12, 0)).toSecsSinceEpoch();

        QVERIFY(Query::parse(QStringLiteral("date>2026-01-01")).matches(e));
        QVERIFY(!Query::parse(QStringLiteral("date>2027-01-01")).matches(e));
        QVERIFY(Query::parse(QStringLiteral("date<2027-01-01")).matches(e));
        QVERIFY(!Query::parse(QStringLiteral("date<2026-01-01")).matches(e));

        qint64 secs = 0;
        QVERIFY(parseDateToken(QStringLiteral("2026-01-31"), &secs));
        QCOMPARE(secs, QDateTime(QDate(2026, 1, 31), QTime(0, 0)).toSecsSinceEpoch());
        QVERIFY(!parseDateToken(QStringLiteral("not-a-date"), &secs));
    }

    void combinedOperators()
    {
        IndexEntry hit;
        hit.path = QStringLiteral("/home/u/Downloads/report-2026.pdf");
        hit.size = 50 * 1024 * 1024;
        hit.mtime = QDateTime(QDate(2026, 3, 1), QTime(0, 0)).toSecsSinceEpoch();

        Query q = Query::parse(QStringLiteral("report path:Downloads size>10MB date>2026-01-01"));
        QVERIFY(q.matches(hit));

        hit.size = 5;
        QVERIFY(!q.matches(hit));
    }

    void badTokensDoNotCrash()
    {
        QString error;
        Query q = Query::parse(QStringLiteral("size>whatever date>nonsense"), &error);
        QVERIFY(!error.isEmpty());
        // Still usable: matched against entries without constraints applied
        // for the malformed tokens.
        IndexEntry e;
        e.path = QStringLiteral("/x/y");
        QVERIFY(q.matches(e));
    }
};

QTEST_MAIN(TestQuery)
#include "test_query.moc"
