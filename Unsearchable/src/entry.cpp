// OpenWare Unsearchable — index entry implementation.
// SPDX-License-Identifier: MIT
#include "entry.h"

#include <QDateTime>
#include <QDir>
#include <QRegularExpression>

#include <algorithm>

namespace ow {

QString IndexEntry::fileName() const
{
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash >= 0 ? path.mid(slash + 1) : path;
}

QString IndexEntry::extension() const
{
    const QString name = fileName();
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == name.size() - 1)
        return QString();
    return name.mid(dot + 1).toLower();
}

bool parseSizeToken(const QString &text, quint64 *out)
{
    static const QRegularExpression re(
        QStringLiteral("^([0-9]*\\.?[0-9]+)\\s*(b|kb|k|mb|m|gb|g|tb|t|kib|mib|gib|tib)?$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(text.trimmed());
    if (!m.hasMatch())
        return false;
    bool ok = false;
    const double value = m.captured(1).toDouble(&ok);
    if (!ok)
        return false;
    const QString unit = m.captured(2).toLower();
    double multiplier = 1.0;
    if (unit == QLatin1String("kb") || unit == QLatin1String("k") || unit == QLatin1String("kib"))
        multiplier = 1024.0;
    else if (unit == QLatin1String("mb") || unit == QLatin1String("m") || unit == QLatin1String("mib"))
        multiplier = 1024.0 * 1024.0;
    else if (unit == QLatin1String("gb") || unit == QLatin1String("g") || unit == QLatin1String("gib"))
        multiplier = 1024.0 * 1024.0 * 1024.0;
    else if (unit == QLatin1String("tb") || unit == QLatin1String("t") || unit == QLatin1String("tib"))
        multiplier = 1024.0 * 1024.0 * 1024.0 * 1024.0;
    if (out)
        *out = static_cast<quint64>(value * multiplier);
    return true;
}

bool parseDateToken(const QString &text, qint64 *out)
{
    const QDate date = QDate::fromString(text.trimmed(), QStringLiteral("yyyy-MM-dd"));
    if (!date.isValid())
        return false;
    if (out)
        *out = QDateTime(date, QTime(0, 0)).toSecsSinceEpoch();
    return true;
}

Query Query::parse(const QString &text, QString *error)
{
    Query q;
    const QStringList tokens = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &raw : tokens) {
        const QString tok = raw.trimmed();
        if (tok.isEmpty())
            continue;
        if (tok.startsWith(QLatin1String("ext:"), Qt::CaseInsensitive)) {
            q.extension = tok.mid(4).toLower();
        } else if (tok.startsWith(QLatin1String("path:"), Qt::CaseInsensitive)) {
            q.pathSubstrings.append(tok.mid(5));
        } else if (tok.startsWith(QLatin1String("size>"), Qt::CaseInsensitive)
                   || tok.startsWith(QLatin1String("size<"), Qt::CaseInsensitive)) {
            const bool greater = tok.at(4) == QLatin1Char('>');
            quint64 bytes = 0;
            if (!parseSizeToken(tok.mid(5), &bytes)) {
                if (error) *error = QStringLiteral("Bad size in: %1").arg(tok);
                continue;
            }
            q.sizeConstraints.push_back({ greater, bytes });
        } else if (tok.startsWith(QLatin1String("date>"), Qt::CaseInsensitive)
                   || tok.startsWith(QLatin1String("date<"), Qt::CaseInsensitive)) {
            const bool after = tok.at(4) == QLatin1Char('>');
            qint64 secs = 0;
            if (!parseDateToken(tok.mid(5), &secs)) {
                if (error) *error = QStringLiteral("Bad date in: %1 (use YYYY-MM-DD)").arg(tok);
                continue;
            }
            q.dateConstraints.push_back({ after, secs });
        } else {
            q.substrings.append(tok);
        }
    }
    return q;
}

bool Query::matches(const IndexEntry &e) const
{    const QString name = e.fileName();
    for (const QString &s : substrings)
        if (!name.contains(s, Qt::CaseInsensitive))
            return false;
    for (const QString &s : pathSubstrings)
        if (!e.path.contains(s, Qt::CaseInsensitive))
            return false;
    if (!extension.isEmpty() && e.extension() != extension)
        return false;
    for (const auto &c : sizeConstraints) {
        if (c.first && !(e.size > c.second))
            return false;
        if (!c.first && !(e.size < c.second))
            return false;
    }
    for (const auto &c : dateConstraints) {
        if (c.first && !(e.mtime >= c.second))
            return false;
        if (!c.first && !(e.mtime < c.second))
            return false;
    }
    return true;
}

QString formatSize(quint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    double v = static_cast<double>(bytes);
    QStringList units = { QStringLiteral("KB"), QStringLiteral("MB"),
                          QStringLiteral("GB"), QStringLiteral("TB"), QStringLiteral("PB") };
    int unit = -1;
    do {
        v /= 1024.0;
        ++unit;
    } while (v >= 1024.0 && unit < units.size() - 1);
    return QStringLiteral("%1 %2").arg(v, 0, 'f', v >= 100 ? 0 : (v >= 10 ? 1 : 2))
        .arg(units.at(unit));
}

QString formatTime(qint64 epochSecs)
{
    if (epochSecs == 0)
        return QStringLiteral("\u2014");
    return QDateTime::fromSecsSinceEpoch(epochSecs).toString(
        QStringLiteral("yyyy-MM-dd HH:mm"));
}

} // namespace ow
