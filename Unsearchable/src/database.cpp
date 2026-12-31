// OpenWare Unsearchable — SQLite index persistence implementation.
// SPDX-License-Identifier: MIT
#include "database.h"

#include <QDateTime>
#include <QDir>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>

namespace ow {

Database::Database(QSqlDatabase db)
    : db_(db)
{
}

Database::~Database() = default;

QSqlDatabase Database::openConnection(const QString &indexPath, const QString &connectionName)
{
    QSqlDatabase db = QSqlDatabase::contains(connectionName)
        ? QSqlDatabase::database(connectionName)
        : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
    db.setDatabaseName(indexPath);
    if (!db.isOpen())
        db.open();
    if (db.isOpen()) {
        QSqlQuery q(db);
        q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
        q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    }
    return db;
}

bool Database::execSql(const QString &sql, const QString &what) const
{
    QSqlQuery q(db_);
    if (!q.exec(sql)) {
        lastError_ = QStringLiteral("%1: %2").arg(what, q.lastError().text());
        return false;
    }
    return true;
}

bool Database::execPrepared(QSqlQuery &q, const QString &what) const
{
    if (!q.exec()) {
        lastError_ = QStringLiteral("%1: %2").arg(what, q.lastError().text());
        return false;
    }
    return true;
}

bool Database::createSchema(QString *error)
{
    if (!execSql(QStringLiteral("CREATE TABLE IF NOT EXISTS entries ("
                                "path TEXT PRIMARY KEY, size INTEGER, mtime INTEGER, is_dir INTEGER)"),
                 QStringLiteral("create entries table")))
    {
        if (error) *error = lastError_;
        return false;
    }
    if (!execSql(QStringLiteral("CREATE TABLE IF NOT EXISTS config ("
                                "key TEXT PRIMARY KEY, value TEXT)"),
                 QStringLiteral("create config table")))
    {
        if (error) *error = lastError_;
        return false;
    }
    return true;
}

bool Database::vacuum(QString *error)
{
    if (!execSql(QStringLiteral("VACUUM"), QStringLiteral("vacuum"))) {
        if (error) *error = lastError_;
        return false;
    }
    return true;
}

bool Database::replaceAll(const std::vector<IndexEntry> &entries, QString *error)
{
    db_.transaction();
    if (!execSql(QStringLiteral("DELETE FROM entries"), QStringLiteral("clear entries"))) {
        db_.rollback();
        if (error) *error = lastError_;
        return false;
    }
    if (!upsertBatch(entries, error)) {
        db_.rollback();
        return false;
    }
    if (!db_.commit()) {
        if (error) *error = db_.lastError().text();
        db_.rollback();
        return false;
    }
    return true;
}

bool Database::upsert(const IndexEntry &e, QString *error)
{
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO entries (path, size, mtime, is_dir) "
                             "VALUES (?, ?, ?, ?)"));
    q.addBindValue(e.path);
    q.addBindValue(qlonglong(e.size));
    q.addBindValue(qlonglong(e.mtime));
    q.addBindValue(e.isDir ? 1 : 0);
    return execPrepared(q, QStringLiteral("upsert")) ? true : (error ? (*error = lastError_, false) : false);
}

bool Database::upsertBatch(const std::vector<IndexEntry> &entries, QString *error)
{
    // Note: the SQLite driver does not advertise BatchOperations, so
    // QVariantList batch binding is unreliable. Loop single-row upserts
    // instead — callers wrap this in a transaction, which keeps it fast.
    QSqlQuery q(db_);
    if (!q.prepare(QStringLiteral("INSERT OR REPLACE INTO entries (path, size, mtime, is_dir) "
                                  "VALUES (?, ?, ?, ?)"))) {
        if (error) *error = q.lastError().text();
        return false;
    }
    for (const IndexEntry &e : entries) {
        q.addBindValue(e.path);
        q.addBindValue(qlonglong(e.size));
        q.addBindValue(qlonglong(e.mtime));
        q.addBindValue(e.isDir ? 1 : 0);
        if (!execPrepared(q, QStringLiteral("upsert row"))) {
            if (error) *error = lastError_;
            return false;
        }
        q.finish();
    }
    return true;
}

bool Database::removePath(const QString &path, QString *error)
{
    QSqlQuery q(db_);
    q.prepare(QStringLiteral("DELETE FROM entries WHERE path = ?"));
    q.addBindValue(path);
    return execPrepared(q, QStringLiteral("remove path")) ? true : (error ? (*error = lastError_, false) : false);
}

bool Database::removePrefix(const QString &dirPath, QString *error)
{
    QSqlQuery q(db_);
    QString escaped = dirPath;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('%'), QStringLiteral("\\%"));
    escaped.replace(QLatin1Char('_'), QStringLiteral("\\_"));
    q.prepare(QStringLiteral("DELETE FROM entries WHERE path = ? OR path LIKE ? ESCAPE '\\'"));
    q.addBindValue(dirPath);
    q.addBindValue(escaped + QStringLiteral("/%"));
    return execPrepared(q, QStringLiteral("remove prefix")) ? true : (error ? (*error = lastError_, false) : false);
}

bool Database::loadAll(std::vector<IndexEntry> *out, QString *error) const
{
    out->clear();
    QSqlQuery q(db_);
    q.setForwardOnly(true);
    if (!q.exec(QStringLiteral("SELECT path, size, mtime, is_dir FROM entries"))) {
        lastError_ = QStringLiteral("load all: %1").arg(q.lastError().text());
        if (error) *error = lastError_;
        return false;
    }
    while (q.next()) {
        IndexEntry e;
        e.path = q.value(0).toString();
        e.size = q.value(1).toULongLong();
        e.mtime = q.value(2).toLongLong();
        e.isDir = q.value(3).toInt() != 0;
        out->push_back(std::move(e));
    }
    return true;
}

bool Database::saveConfig(const QStringList &roots, const QStringList &excludes, QString *error)
{
    if (!execSql(QStringLiteral("DELETE FROM config"), QStringLiteral("clear config"))) {
        if (error) *error = lastError_;
        return false;
    }
    {
        QSqlQuery ins(db_);
        ins.prepare(QStringLiteral("INSERT INTO config (key, value) VALUES ('roots', ?)"));
        ins.addBindValue(roots.join(QLatin1Char('\n')));
        if (!execPrepared(ins, QStringLiteral("save roots"))) {
            if (error) *error = lastError_;
            return false;
        }
    }
    {
        QSqlQuery ins(db_);
        ins.prepare(QStringLiteral("INSERT INTO config (key, value) VALUES ('excludes', ?)"));
        ins.addBindValue(excludes.join(QLatin1Char('\n')));
        if (!execPrepared(ins, QStringLiteral("save excludes"))) {
            if (error) *error = lastError_;
            return false;
        }
    }
    return true;
}

bool Database::loadConfig(QStringList *roots, QStringList *excludes, QString *error) const
{
    roots->clear();
    excludes->clear();
    QSqlQuery q(db_);
    q.setForwardOnly(true);
    if (!q.exec(QStringLiteral("SELECT key, value FROM config"))) {
        lastError_ = QStringLiteral("load config: %1").arg(q.lastError().text());
        if (error) *error = lastError_;
        return false;
    }
    while (q.next()) {
        const QString key = q.value(0).toString();
        const QString value = q.value(1).toString();
        if (key == QLatin1String("roots"))
            *roots = value.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        else if (key == QLatin1String("excludes"))
            *excludes = value.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    }
    return true;
}

} // namespace ow
