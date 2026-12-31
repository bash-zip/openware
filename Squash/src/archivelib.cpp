// OpenWare Squash — libarchive wrapper implementation.
// SPDX-License-Identifier: MIT
#include "archivelib.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <archive.h>
#include <archive_entry.h>

#include <QRegularExpression>
#include <QRegularExpression>

#include <sys/stat.h>
#include <cstring>

namespace ow {

const QList<SquashFormat> &formats()
{
    static const QList<SquashFormat> list = {
        { QStringLiteral("tar"),     QStringLiteral("tar (uncompressed)"),      QStringLiteral(".tar"),     true },
        { QStringLiteral("tar.gz"),  QStringLiteral("tar + gzip"),              QStringLiteral(".tar.gz"),  true },
        { QStringLiteral("tar.bz2"), QStringLiteral("tar + bzip2"),             QStringLiteral(".tar.bz2"), true },
        { QStringLiteral("tar.xz"),  QStringLiteral("tar + xz"),                QStringLiteral(".tar.xz"),  true },
        { QStringLiteral("tar.zst"), QStringLiteral("tar + zstd"),              QStringLiteral(".tar.zst"), true },
        { QStringLiteral("tar.lzma"),QStringLiteral("tar + lzma (legacy)"),     QStringLiteral(".tar.lzma"),true },
        { QStringLiteral("tar.lzo"), QStringLiteral("tar + lzop"),              QStringLiteral(".tar.lzo"), true },
        { QStringLiteral("zip"),     QStringLiteral("zip"),                     QStringLiteral(".zip"),     true },
        { QStringLiteral("7z"),      QStringLiteral("7-Zip"),                   QStringLiteral(".7z"),      true },
        // Extract-only formats (created by other tools; libarchive reads them).
        { QStringLiteral("rar"),     QStringLiteral("RAR (extract only)"),      QStringLiteral(".rar"),     false },
        { QStringLiteral("tar.lz"),  QStringLiteral("tar + lzip (extract only)"), QStringLiteral(".tar.lz"), false },
        { QStringLiteral("tar.br"),  QStringLiteral("tar + brotli (extract only)"), QStringLiteral(".tar.br"), false },
        { QStringLiteral("tar.sz"),  QStringLiteral("tar + snappy (extract only)"), QStringLiteral(".tar.sz"), false },
        { QStringLiteral("tar.Z"),   QStringLiteral("tar + compress (extract only)"), QStringLiteral(".tar.Z"), false },
    };
    return list;
}

const SquashFormat *formatById(const QString &id)
{
    for (const SquashFormat &f : formats())
        if (f.id == id)
            return &f;
    return nullptr;
}

namespace {


QString archiveErrorText(struct archive *a, const char *context)
{
    return QStringLiteral("%1: %2")
        .arg(QString::fromLatin1(context),
             QString::fromLocal8Bit(archive_error_string(a) ? archive_error_string(a) : ""));
}

bool isUnsafeEntryPath(const QString &path)
{
    if (path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1Char('\\')))
        return true;
    static const QRegularExpression slashSplit(QStringLiteral("[\\\\/]"));
    const QStringList parts = path.split(slashSplit);
    for (const QString &part : parts)
        if (part == QLatin1String(".."))
            return true;
    // Windows-style drive letters.
    if (path.size() > 1 && path.at(1) == QLatin1Char(':'))
        return true;
    return false;
}

bool shouldRecurse(const QFileInfo &info)
{
    return info.isDir() && !info.isSymLink();
}

void collectFiles(const QString &path, const QString &archiveRootName,
                  QStringList *outDirs, QList<QPair<QString, QString>> *outFiles)
{
    // outFiles: pairs of (fsPath, archivePath); outDirs: archive dirs to add first.
    QFileInfo info(path);
    if (shouldRecurse(info)) {
        outDirs->append(archiveRootName);
        QDirIterator it(path, QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString p = it.next();
            const QString rel = QDir(path).relativeFilePath(p);
            QFileInfo pi(p);
            if (pi.isDir() && !pi.isSymLink())
                outDirs->append(archiveRootName + QLatin1Char('/') + rel);
            else if (pi.isFile())
                outFiles->append({ p, archiveRootName + QLatin1Char('/') + rel });
        }
    } else if (info.isFile()) {
        outFiles->append({ path, archiveRootName });
    }
}

QString archiveNameFor(const QFileInfo &info)
{
    // Single file keeps its name; a folder is stored with its folder name.
    return info.fileName();
}

} // namespace

qint64 ArchiveLib::measurePaths(const QStringList &paths, qint64 *fileCount)
{
    qint64 total = 0;
    qint64 count = 0;
    for (const QString &path : paths) {
        QFileInfo info(path);
        if (info.isFile()) {
            total += info.size();
            ++count;
        } else if (shouldRecurse(info)) {
            QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                            QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const qint64 size = QFileInfo(it.next()).size();
                if (size > 0) {
                    total += size;
                    ++count;
                }
            }
        }
    }
    if (fileCount)
        *fileCount = count;
    return total;
}

bool ArchiveLib::createArchive(const CreateOptions &options, ProgressFn onProgress,
                               CancelFn *cancel, QString *error)
{
    const SquashFormat *fmt = formatById(options.formatId);
    if (!fmt || !fmt->canCreate) {
        if (error) *error = QStringLiteral("Format %1 cannot be created by Squash.").arg(options.formatId);
        return false;
    }

    // Gather the entry plan.
    QStringList dirs;
    QList<QPair<QString, QString>> files; // (fsPath, archivePath)
    for (const QString &path : options.paths) {
        QFileInfo info(path);
        collectFiles(path, archiveNameFor(info), &dirs, &files);
    }

    // libarchive setup.
    struct archive *a = archive_write_new();
    if (!a) {
        if (error) *error = QStringLiteral("Out of memory creating archive writer.");
        return false;
    }
    int r = ARCHIVE_OK;
    const QString &id = fmt->id;
    if (id == QLatin1String("zip")) {
        r = archive_write_set_format_zip(a);
    } else if (id == QLatin1String("7z")) {
        r = archive_write_set_format_7zip(a);
    } else if (id == QLatin1String("tar")) {
        r = archive_write_set_format_ustar(a);
    } else {
        // tar + filter.
        r = archive_write_set_format_pax_restricted(a);
        if (r == ARCHIVE_OK) {
            if (id == QLatin1String("tar.gz"))
                r = archive_write_add_filter_gzip(a);
            else if (id == QLatin1String("tar.bz2"))
                r = archive_write_add_filter_bzip2(a);
            else if (id == QLatin1String("tar.xz"))
                r = archive_write_add_filter_xz(a);
            else if (id == QLatin1String("tar.lzma"))
                r = archive_write_add_filter_lzma(a);
            else if (id == QLatin1String("tar.zst"))
                r = archive_write_add_filter_zstd(a);
            else if (id == QLatin1String("tar.lzo"))
                r = archive_write_add_filter_lzop(a);
            else
                r = ARCHIVE_FATAL;
        }
        if (r == ARCHIVE_OK) {
            QByteArray filterName;
            if (id == QLatin1String("tar.gz"))
                filterName = QByteArrayLiteral("gzip");
            else if (id == QLatin1String("tar.bz2"))
                filterName = QByteArrayLiteral("bzip2");
            else if (id == QLatin1String("tar.xz"))
                filterName = QByteArrayLiteral("xz");
            else if (id == QLatin1String("tar.lzma"))
                filterName = QByteArrayLiteral("lzma");
            else if (id == QLatin1String("tar.zst"))
                filterName = QByteArrayLiteral("zstd");
            else if (id == QLatin1String("tar.lzo"))
                filterName = QByteArrayLiteral("lzop");
            if (!filterName.isEmpty()) {
                r = archive_write_set_filter_option(a, filterName.constData(), "compression-level",
                                                    QByteArray::number(qBound(1, options.level, 9)).constData());
            }
        }
    }
    if (r != ARCHIVE_OK) {
        if (error) *error = archiveErrorText(a, "Format setup failed");
        archive_write_free(a);
        return false;
    }

    r = archive_write_open_filename_w(a, options.outputPath.toStdWString().c_str());
    if (r != ARCHIVE_OK) {
        if (error) *error = archiveErrorText(a, "Cannot create output file");
        archive_write_free(a);
        return false;
    }

    const qint64 totalBytes = measurePaths(options.paths);
    qint64 bytesDone = 0;
    bool ok = true;
    QString localError;

    auto addDirEntry = [&](const QString &archivePath) -> bool {
        struct archive_entry *entry = archive_entry_new();
        archive_entry_set_pathname(entry, (archivePath + QLatin1Char('/')).toUtf8().constData());
        archive_entry_set_filetype(entry, AE_IFDIR);
        archive_entry_set_perm(entry, 0755);
        archive_entry_set_mtime(entry, time(nullptr), 0);
        const int r2 = archive_write_header(a, entry);
        archive_entry_free(entry);
        if (r2 != ARCHIVE_OK) {
            localError = archiveErrorText(a, "Write header failed");
            return false;
        }
        return true;
    };

    for (const QString &dir : dirs) {
        if (cancel && cancel->load()) { ok = false; localError = QStringLiteral("cancelled"); break; }
        if (!addDirEntry(dir)) { ok = false; break; }
        if (onProgress) {
            ProgressInfo pi;
            pi.bytesDone = bytesDone;
            pi.bytesTotal = totalBytes;
            pi.currentPath = dir;
            onProgress(pi);
        }
    }

    for (const auto &pair : files) {
        if (!ok)
            break;
        if (cancel && cancel->load()) { ok = false; localError = QStringLiteral("cancelled"); break; }
        const QString &fsPath = pair.first;
        const QString &archivePath = pair.second;

        struct archive *disk = archive_read_disk_new();
        archive_read_disk_set_standard_lookup(disk);
        struct archive_entry *entry = archive_entry_new();
        struct stat st;
        if (::stat(fsPath.toLocal8Bit().constData(), &st) != 0) {
            localError = QStringLiteral("Cannot stat %1").arg(fsPath);
            archive_entry_free(entry);
            archive_read_free(disk);
            ok = false;
            break;
        }

        QFile file(fsPath);
        if (!file.open(QIODevice::ReadOnly)) {
            localError = QStringLiteral("Cannot open %1: %2").arg(fsPath, file.errorString());
            archive_entry_free(entry);
            archive_read_free(disk);
            ok = false;
            break;
        }

        archive_entry_copy_stat(entry, &st);
        // Fill extended metadata from the open file descriptor (never by
        // name: the entry is renamed below).
        if (archive_read_disk_entry_from_file(disk, entry, static_cast<int>(file.handle()), nullptr)
            != ARCHIVE_OK) {
            localError = archiveErrorText(disk, "Metadata lookup failed");
            archive_entry_free(entry);
            archive_read_free(disk);
            ok = false;
            break;
        }
        archive_entry_set_pathname(entry, archivePath.toUtf8().constData());

        if (archive_write_header(a, entry) != ARCHIVE_OK) {
            localError = archiveErrorText(a, "Write header failed");
            archive_entry_free(entry);
            archive_read_free(disk);
            ok = false;
            break;
        }

        // Stream file content.
        const qint64 fileSize = st.st_size;
        qint64 fileDone = 0;
        constexpr qint64 kChunk = 1024 * 1024;
        QByteArray buf(int(kChunk), Qt::Uninitialized);
        while (ok) {
            if (cancel && cancel->load()) { ok = false; localError = QStringLiteral("cancelled"); break; }
            const qint64 n = file.read(buf.data(), kChunk);
            if (n < 0) {
                localError = QStringLiteral("Read error in %1: %2").arg(fsPath, file.errorString());
                ok = false;
                break;
            }
            if (n == 0)
                break;
            const la_ssize_t written = archive_write_data(a, buf.constData(), n);
            if (written < 0 || quint64(written) != quint64(n)) {
                localError = archiveErrorText(a, "Write data failed");
                ok = false;
                break;
            }
            fileDone += n;
            bytesDone += n;
            if (onProgress) {
                ProgressInfo pi;
                pi.bytesDone = bytesDone;
                pi.bytesTotal = totalBytes;
                pi.currentPath = archivePath;
                onProgress(pi);
            }
        }
        Q_UNUSED(fileDone);
        file.close();
        archive_entry_free(entry);
        archive_read_free(disk);
    }

    if (ok && archive_write_close(a) != ARCHIVE_OK) {
        ok = false;
        localError = archiveErrorText(a, "Finalize failed");
    }
    archive_write_free(a);

    if (!ok && !localError.isEmpty()) {
        QFile::remove(options.outputPath); // no half-written archives
        if (error) *error = localError;
        return false;
    }
    return ok;
}

bool ArchiveLib::listArchive(const QString &archivePath, QList<ArchiveEntryInfo> *out,
                             CancelFn *cancel, QString *error)
{
    struct archive *a = archive_read_new();
    archive_read_support_format_all(a);
    archive_read_support_filter_all(a);
    if (archive_read_open_filename_w(a, archivePath.toStdWString().c_str(), 1024 * 64) != ARCHIVE_OK) {
        if (error) *error = archiveErrorText(a, "Cannot open archive");
        archive_read_free(a);
        return false;
    }

    bool ok = true;
    QString localError;
    struct archive_entry *entry = nullptr;
    while (ok) {
        if (cancel && cancel->load()) { ok = false; localError = QStringLiteral("cancelled"); break; }
        const int r = archive_read_next_header(a, &entry);
        if (r == ARCHIVE_EOF)
            break;
        if (r < ARCHIVE_WARN) {
            localError = archiveErrorText(a, "Read header failed");
            ok = false;
            break;
        }
        ArchiveEntryInfo info;
        info.path = QString::fromWCharArray(archive_entry_pathname_w(entry));
        info.size = quint64(archive_entry_size(entry));
        info.isDir = archive_entry_filetype(entry) == AE_IFDIR;
        info.mtime = QDateTime::fromSecsSinceEpoch(qint64(archive_entry_mtime(entry)));
        out->append(info);
        // Skip data so we advance to the next header.
        if (archive_read_data_skip(a) < ARCHIVE_WARN) {
            localError = archiveErrorText(a, "Skip data failed");
            ok = false;
        }
    }
    archive_read_free(a);
    if (!ok && error) *error = localError;
    return ok;
}

bool ArchiveLib::extractArchive(const QString &archivePath, const QString &destDir,
                                ProgressFn onProgress, CancelFn *cancel, QString *error)
{
    QDir().mkpath(destDir);

    // Pre-pass listing for progress totals.
    QList<ArchiveEntryInfo> listing;
    qint64 totalBytes = -1;
    if (listArchive(archivePath, &listing, cancel, nullptr))
        totalBytes = 0;
    for (const ArchiveEntryInfo &e : listing)
        totalBytes += qint64(e.size);

    struct archive *in = archive_read_new();
    archive_read_support_format_all(in);
    archive_read_support_filter_all(in);
    struct archive *out = archive_write_disk_new();
    archive_write_disk_set_options(out,
                                   ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_PERM
                                       | ARCHIVE_EXTRACT_SECURE_SYMLINKS
                                       | ARCHIVE_EXTRACT_SECURE_NODOTDOT);
    archive_write_disk_set_standard_lookup(out);

    if (archive_read_open_filename_w(in, archivePath.toStdWString().c_str(), 1024 * 64) != ARCHIVE_OK) {
        if (error) *error = archiveErrorText(in, "Cannot open archive");
        archive_read_free(in);
        archive_write_free(out);
        return false;
    }

    qint64 bytesDone = 0;
    bool ok = true;
    QString localError;
    struct archive_entry *entry = nullptr;

    for (;;) {
        if (cancel && cancel->load()) { ok = false; localError = QStringLiteral("cancelled"); break; }
        int r = archive_read_next_header(in, &entry);
        if (r == ARCHIVE_EOF)
            break;
        if (r < ARCHIVE_WARN) {
            localError = archiveErrorText(in, "Read header failed");
            ok = false;
            break;
        }

        QString path = QString::fromWCharArray(archive_entry_pathname_w(entry));
        if (isUnsafeEntryPath(path)) {
            archive_read_data_skip(in);
            continue;
        }
        // Never let a symlink or hardlink target escape the destination.
        if (const char *link = archive_entry_symlink(entry)) {
            if (isUnsafeEntryPath(QString::fromUtf8(link))) {
                archive_read_data_skip(in);
                continue;
            }
        }
        if (const char *link = archive_entry_hardlink(entry)) {
            if (isUnsafeEntryPath(QString::fromUtf8(link))) {
                archive_read_data_skip(in);
                continue;
            }
        }
        // Normalize and bind to destination.
        const QString target = QDir(destDir).absoluteFilePath(path);
        archive_entry_set_pathname(entry, target.toUtf8().constData());

        r = archive_write_header(out, entry);
        if (r < ARCHIVE_WARN) {
            localError = archiveErrorText(out, "Write header failed");
            ok = false;
            break;
        }
        if (archive_entry_size(entry) <= 0) {
            if (archive_write_finish_entry(out) < ARCHIVE_WARN) {
                localError = archiveErrorText(out, "Finish entry failed");
                ok = false;
                break;
            }
            continue;
        }

        // Stream the entry data.
        const void *block = nullptr;
        size_t size = 0;
        la_int64_t offset = 0;
        for (;;) {
            if (cancel && cancel->load()) { ok = false; localError = QStringLiteral("cancelled"); break; }
            r = archive_read_data_block(in, &block, &size, &offset);
            if (r == ARCHIVE_EOF) {
                bytesDone += qint64(archive_entry_size(entry));
                break;
            }
            if (r < ARCHIVE_WARN) {
                localError = archiveErrorText(in, "Read data failed");
                ok = false;
                break;
            }
            r = archive_write_data_block(out, block, size, offset);
            if (r < ARCHIVE_WARN) {
                localError = archiveErrorText(out, "Write data failed");
                ok = false;
                break;
            }
            if (onProgress) {
                ProgressInfo pi;
                pi.bytesDone = bytesDone + qint64(size);
                pi.bytesTotal = totalBytes;
                pi.currentPath = path;
                onProgress(pi);
            }
        }
        if (!ok)
            break;
        if (archive_write_finish_entry(out) < ARCHIVE_WARN) {
            localError = archiveErrorText(out, "Finish entry failed");
            ok = false;
            break;
        }
    }

    if (ok && archive_write_close(out) < ARCHIVE_WARN) {
        ok = false;
        localError = archiveErrorText(out, "Finalize failed");
    }
    archive_read_free(in);
    archive_write_free(out);

    if (!ok && error) *error = localError;
    return ok;
}

} // namespace ow
