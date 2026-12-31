// OpenWare Hashographic — hashing engine.
// SPDX-License-Identifier: MIT
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>

namespace ow {

// Supported algorithms. Values double as table column indices.
enum class HashAlgo {
    Md5 = 0,
    Sha1,
    Sha256,
    Sha512,
    Blake2b256,
    Blake3,
    Count, // sentinel
};

struct AlgoInfo {
    HashAlgo algo;
    const char *name;      // short name for UI ("MD5")
    const char *jsonName;  // name in checksum files ("md5")
};

const QList<AlgoInfo> &allAlgorithms();
QString algoName(HashAlgo algo);

// Streaming file hasher. One instance hashes one file with a set of
// algorithms and reports results; a static helper handles comparisons.
class FileHasher {
public:
    // Hashes `path` with `algos` in 1 MiB chunks. Returns false on I/O
    // error (reason in `error`). `onProgress` is called with bytes processed
    // so far; hashing aborts (returning false) when it returns false or when
    // `cancel` becomes true.
    static bool hashFile(const QString &path, const QList<HashAlgo> &algos,
                         QHash<HashAlgo, QString> *out,
                         std::function<bool(qint64 bytesDone)> onProgress,
                         std::atomic<bool> *cancel, QString *error);

    // Normalises a human-provided checksum: lower-case hex, no whitespace,
    // optional "algorithm:" prefixes and file-name suffixes stripped
    // (e.g. "<hash>  file.txt" or "SHA256 (<file>) = <hash>").
    static QString normalizeChecksum(QString text);

    static bool checksumsMatch(const QString &expected, const QString &actual);

    // Whether this build can compute the given algorithm (BLAKE3 is
    // optional and depends on libblake3 being available at build time).
    static bool isAvailable(HashAlgo algo);
};

} // namespace ow
