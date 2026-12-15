// OpenWare DirectStats — shared helpers implementation.
// SPDX-License-Identifier: MIT
#include "nodes.h"

#include <QHash>
#include <QRegularExpression>

#include <QDateTime>

namespace ow {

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

QString formatTime(time_t t)
{
    if (t == 0)
        return QStringLiteral("\u2014");
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(t)).toString(
        QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString fileExtension(const QString &fileName)
{
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    // Dotfiles (.bashrc) and names without a dot have no extension.
    if (dot <= 0 || dot == fileName.size() - 1)
        return QString();
    QString ext = fileName.mid(dot + 1).toLower();
    // Treat compound archive extensions like tar.gz / tar.xz as one unit.
    if (ext == QLatin1String("gz") || ext == QLatin1String("xz")
        || ext == QLatin1String("bz2") || ext == QLatin1String("zst")) {
        const int prev = fileName.lastIndexOf(QLatin1Char('.'), dot - 1);
        if (prev > 0 && fileName.mid(prev + 1, dot - prev - 1).compare(QLatin1String("tar"), Qt::CaseInsensitive) == 0)
            ext = QStringLiteral("tar.") + ext;
    }
    return ext;
}

namespace {

struct CategorySpec {
    QString name;
    QStringList extensions;
    QColor color;
};

const QList<CategorySpec> &categories()
{
    static const QList<CategorySpec> list = {
        { QStringLiteral("Video"), { "mkv", "mp4", "avi", "mov", "webm", "wmv", "flv", "m4v", "mpg", "mpeg" }, QColor(0x8e6bbf) },
        { QStringLiteral("Audio"), { "mp3", "flac", "wav", "ogg", "oga", "m4a", "opus", "wma", "aac" }, QColor(0x5f9ed1) },
        { QStringLiteral("Images"), { "png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "tiff", "ico", "heic", "raw", "avif" }, QColor(0x58a862) },
        { QStringLiteral("Archives"), { "zip", "tar.gz", "tar.xz", "tar.bz2", "tar.zst", "tar", "gz", "xz", "bz2", "zst", "7z", "rar", "iso" }, QColor(0xd19c4a) },
        { QStringLiteral("Documents"), { "pdf", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "odt", "ods", "odp", "txt", "md", "epub" }, QColor(0xd16a6a) },
        { QStringLiteral("Code"), { "h", "c", "cpp", "hpp", "py", "js", "ts", "rs", "go", "java", "sh", "css", "html", "json", "xml", "qml", "lua" }, QColor(0x6fbfb2) },
        { QStringLiteral("Disk Images"), { "img", "qcow2", "vdi", "vmdk", "dd" }, QColor(0x999999) },
    };
    return list;
}

QHash<QString, QColor> &extensionColorCache()
{
    static QHash<QString, QColor> cache;
    return cache;
}

QColor hashedColor(const QString &extension)
{
    // Deterministic muted hue from the extension name.
    quint32 h = 2166136261u;
    for (const QChar ch : extension)
        h = (h ^ static_cast<quint32>(ch.unicode())) * 16777619u;
    const int hue = static_cast<int>((h % 360));
    return QColor::fromHsv(hue, 110, 170);
}

} // namespace

QString categoryForExtension(const QString &extension)
{
    if (extension.isEmpty())
        return QStringLiteral("(no extension)");
    for (const CategorySpec &c : categories())
        if (c.extensions.contains(extension))
            return c.name;
    return QStringLiteral("Other");
}

QColor colorForExtension(const QString &extension)
{
    auto &cache = extensionColorCache();
    auto it = cache.constFind(extension);
    if (it != cache.constEnd())
        return *it;
    QColor color;
    if (extension.isEmpty())
        color = QColor(0x8a8a8a);
    else {
        const QString category = categoryForExtension(extension);
        bool found = false;
        for (const CategorySpec &c : categories()) {
            if (c.name == category) {
                // Vary lightness slightly per extension inside a category.
                color = c.color;
                found = true;
                break;
            }
        }
        if (!found)
            color = hashedColor(extension);
    }
    cache.insert(extension, color);
    return color;
}

QColor colorForCategory(const QString &category)
{
    for (const CategorySpec &c : categories())
        if (c.name == category)
            return c.color;
    return QColor(0x6f6f6f);
}

} // namespace ow
