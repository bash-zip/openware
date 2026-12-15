// OpenWare Unsearchable — index entry and shared helpers.
// SPDX-License-Identifier: MIT
#pragma once

#include <QString>
#include <QStringList>
#include <QDateTime>

#include <cstdint>
#include <vector>

namespace ow {

struct IndexEntry {
    QString path;       // absolute path
    quint64 size = 0;
    qint64 mtime = 0;   // seconds since epoch
    bool isDir = false;

    QString fileName() const;
    QString extension() const;
};

// Parse a size string like "10", "10KB", "1.5MB", "2GiB" into bytes.
// Returns false on error.
bool parseSizeToken(const QString &text, quint64 *out);

// Parse "2026-01-31" into epoch seconds (start of day, local time).
bool parseDateToken(const QString &text, qint64 *out);

// Result sorting keys.
enum class SortKey { Path, Name, Size, Modified };

// A parsed query: AND-combined constraints.
struct Query {
    QStringList substrings;            // filename substrings, case-insensitive
    QStringList pathSubstrings;        // full-path substrings (from path:...)
    QString extension;                 // from ext:...
    std::vector<QPair<bool, quint64>> sizeConstraints; // (isGreaterThan, bytes)
    std::vector<QPair<bool, qint64>> dateConstraints;  // (isAfter, epoch secs)
    SortKey sortKey = SortKey::Path;
    bool sortAscending = true;

    static Query parse(const QString &text, QString *error = nullptr);
    bool matches(const IndexEntry &e) const;
};

// Human readable size, e.g. "1.4 GB" (shared with DirectStats' formatting).
QString formatSize(quint64 bytes);

// Human readable local date/time.
QString formatTime(qint64 epochSecs);

} // namespace ow
