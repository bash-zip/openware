// OpenWare Hashographic — hashing engine implementation.
// SPDX-License-Identifier: MIT
#include "hasher.h"

#include <QFile>
#include <QRegularExpression>

#ifdef OW_HAVE_BLAKE3
#include <blake3.h>
#endif

#include <QCryptographicHash>

#include <cstring>

namespace ow {

const QList<AlgoInfo> &allAlgorithms()
{
    static const QList<AlgoInfo> list = {
        { HashAlgo::Md5, "MD5", "md5" },
        { HashAlgo::Sha1, "SHA-1", "sha1" },
        { HashAlgo::Sha256, "SHA-256", "sha256" },
        { HashAlgo::Sha512, "SHA-512", "sha512" },
        { HashAlgo::Blake2b256, "BLAKE2b-256", "blake2b256" },
        { HashAlgo::Blake3, "BLAKE3", "blake3" },
    };
    return list;
}

QString algoName(HashAlgo algo)
{
    for (const AlgoInfo &info : allAlgorithms())
        if (info.algo == algo)
            return QString::fromLatin1(info.name);
    return QStringLiteral("?");
}

bool FileHasher::isAvailable(HashAlgo algo)
{
    if (algo == HashAlgo::Blake3) {
#ifdef OW_HAVE_BLAKE3
        return true;
#else
        return false;
#endif
    }
    return algo >= HashAlgo::Md5 && algo < HashAlgo::Count;
}

namespace {

QCryptographicHash::Algorithm qtAlgo(HashAlgo algo)
{
    switch (algo) {
    case HashAlgo::Md5: return QCryptographicHash::Md5;
    case HashAlgo::Sha1: return QCryptographicHash::Sha1;
    case HashAlgo::Sha256: return QCryptographicHash::Sha256;
    case HashAlgo::Sha512: return QCryptographicHash::Sha512;
    case HashAlgo::Blake2b256: return QCryptographicHash::Blake2b_256;
    default: return QCryptographicHash::Md5; // unreachable for valid input
    }
}

struct Blake3State {
#ifdef OW_HAVE_BLAKE3
    blake3_hasher hasher = {};
#endif
};

} // namespace

bool FileHasher::hashFile(const QString &path, const QList<HashAlgo> &algos,
                          QHash<HashAlgo, QString> *out,
                          std::function<bool(qint64)> onProgress,
                          std::atomic<bool> *cancel, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QObject::tr("Cannot open %1: %2").arg(path, file.errorString());
        return false;
    }

    QList<QCryptographicHash *> qtHashers;
    for (HashAlgo a : algos) {
        if (a == HashAlgo::Blake3)
            continue; // handled natively below
        qtHashers.append(new QCryptographicHash(qtAlgo(a)));
    }
#ifdef OW_HAVE_BLAKE3
    Blake3State b3;
    const bool wantB3 = algos.contains(HashAlgo::Blake3);
    if (wantB3)
        blake3_hasher_init(&b3.hasher);
#else
    if (algos.contains(HashAlgo::Blake3)) {
        qDeleteAll(qtHashers);
        if (error)
            *error = QObject::tr("BLAKE3 support is not compiled in.");
        return false;
    }
#endif

    constexpr qint64 kChunk = 1024 * 1024;
    qint64 done = 0;
    QByteArray chunk(kChunk, Qt::Uninitialized);
    bool ok = true;

    for (;;) {
        if (cancel && cancel->load()) {
            ok = false;
            if (error) *error = QStringLiteral("cancelled");
            break;
        }
        const qint64 n = file.read(chunk.data(), kChunk);
        if (n < 0) {
            if (error) *error = QObject::tr("Read error in %1: %2").arg(path, file.errorString());
            ok = false;
            break;
        }
        if (n == 0)
            break;
        const QByteArray data = chunk.left(int(n));
        for (QCryptographicHash *h : qtHashers)
            h->addData(data);
#ifdef OW_HAVE_BLAKE3
        if (wantB3)
            blake3_hasher_update(&b3.hasher, chunk.constData(), size_t(n));
#endif
        done += n;
        if (onProgress && !onProgress(done)) {
            ok = false;
            if (error && !cancel) *error = QStringLiteral("cancelled");
            break;
        }
    }

    if (ok) {
        int idx = 0;
        for (HashAlgo a : algos) {
            if (a == HashAlgo::Blake3)
                continue;
            out->insert(a, QString::fromLatin1(qtHashers.at(idx)->result().toHex()));
            ++idx;
        }
#ifdef OW_HAVE_BLAKE3
        if (algos.contains(HashAlgo::Blake3)) {
            uint8_t digest[BLAKE3_OUT_LEN];
            blake3_hasher_finalize(&b3.hasher, digest, BLAKE3_OUT_LEN);
            QString hex;
            hex.reserve(BLAKE3_OUT_LEN * 2);
            static const char *digits = "0123456789abcdef";
            for (int b = 0; b < BLAKE3_OUT_LEN; ++b) {
                hex += QLatin1Char(digits[digest[b] >> 4]);
                hex += QLatin1Char(digits[digest[b] & 0xF]);
            }
            out->insert(HashAlgo::Blake3, hex);
        }
#endif
    }

    qDeleteAll(qtHashers);
    return ok;
}

QString FileHasher::normalizeChecksum(QString text)
{
    text = text.trimmed().toLower();
    // Strip "(filename) = " style first (gpg/sha256sum -c windows format):
    // "sha256 (abc.txt) = <hash>" → "<hash>".
    static const QRegularExpression eqPattern(
        QStringLiteral("(?:[a-z0-9]+)?\\s*(?:\\([^)]*\\))?\\s*=\\s*([0-9a-f]{8,})$"));
    auto eqMatch = eqPattern.match(text);
    if (eqMatch.hasMatch())
        text = eqMatch.captured(1);
    // Strip sha256sum-style lines: "<hash> *file" / "<hash>  file".
    const int ws = text.indexOf(QRegularExpression(QStringLiteral("[\\s*]")));
    if (ws > 0)
        text = text.left(ws);
    // Strip a leading "sha256:" style prefix, then keep hex characters only.
    static const QRegularExpression prefixPattern(QStringLiteral("^[a-z0-9]+:"));
    text.remove(prefixPattern);
    static const QRegularExpression nonHex(QStringLiteral("[^0-9a-f]"));
    text.remove(nonHex);
    return text;
}

bool FileHasher::checksumsMatch(const QString &expected, const QString &actual)
{
    const QString e = normalizeChecksum(expected);
    const QString a = normalizeChecksum(actual);
    return !e.isEmpty() && e == a;
}

} // namespace ow
