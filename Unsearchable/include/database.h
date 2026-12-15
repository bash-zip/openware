// OpenWare Unsearchable — SQLite index persistence.
// SPDX-License-Identifier: MIT
#pragma once

#include "entry.h"

#include <QSqlDatabase>
#include <QStringList>

class QSqlQuery;

namespace ow {

// The index is stored in a single SQLite table. All mutating operations run
// inside transactions; the connection used must be opened with
// Database::openConnection (one connection per thread).
class Database {
public:
    explicit Database(QSqlDatabase db);
    ~Database();

    // Opens (creating if needed) an SQLite connection to the index file.
    static QSqlDatabase openConnection(const QString &indexPath, const QString &connectionName);

    bool createSchema(QString *error = nullptr);
    bool vacuum(QString *error = nullptr);

    // Replace the whole index in one transaction.
    bool replaceAll(const std::vector<IndexEntry> &entries, QString *error = nullptr);

    // Incremental updates.
    bool upsert(const IndexEntry &entry, QString *error = nullptr);
    bool upsertBatch(const std::vector<IndexEntry> &entries, QString *error = nullptr);
    bool removePath(const QString &path, QString *error = nullptr);
    bool removePrefix(const QString &dirPath, QString *error = nullptr); // dir and contents

    // Load everything into memory.
    bool loadAll(std::vector<IndexEntry> *out, QString *error = nullptr) const;

    // Persisted configuration: indexed roots and excludes.
    bool saveConfig(const QStringList &roots, const QStringList &excludes,
                    QString *error = nullptr);
    bool loadConfig(QStringList *roots, QStringList *excludes, QString *error = nullptr) const;

    QString lastError() const { return lastError_; }

private:
    bool execSql(const QString &sql, const QString &what) const;
    bool execPrepared(QSqlQuery &q, const QString &what) const;

    QSqlDatabase db_;
    mutable QString lastError_;
};

} // namespace ow
