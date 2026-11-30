// core/FileSystem.cpp
#include "FileSystem.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTextStream>
#include <QtEndian>
#include <QUrl>

#include <zlib.h>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace OpenBlock::FS {

// ---------------------------------------------------------------- atomic ----
bool atomicWrite(const QString& path, const QByteArray& data, QString* error) {
    QFileInfo fi(path);
    if (!ensureFilePathExists(path, error)) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Cannot open %1 for writing: %2").arg(path, file.errorString());
        return false;
    }
    if (file.write(data) != data.size()) {
        if (error) *error = QStringLiteral("Short write on %1: %2").arg(path, file.errorString());
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (error) *error = QStringLiteral("Commit failed on %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

bool atomicCopy(const QString& from, const QString& to, QString* error) {
    QFile src(from);
    if (!src.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Cannot read %1").arg(from);
        return false;
    }
    return atomicWrite(to, src.readAll(), error);
}

// ------------------------------------------------------------ basic ops ----
bool ensureDirectoryExists(const QString& path, QString* error) {
    if (QDir().mkpath(path)) return true;
    if (error) *error = QStringLiteral("Cannot create directory %1").arg(path);
    return false;
}

bool ensureFilePathExists(const QString& file, QString* error) {
    QFileInfo fi(file);
    return ensureDirectoryExists(fi.absolutePath(), error);
}

bool removeFile(const QString& path) {
    return QFile::exists(path) && QFile::remove(path);
}

bool removeDirectoryRecursive(const QString& path) {
    QDir dir(path);
    if (!dir.exists()) return true;
    return dir.removeRecursively();
}

bool moveFile(const QString& from, const QString& to) {
    if (!ensureFilePathExists(to)) return false;
    if (QFile::rename(from, to)) return true;
    // Cross-device rename: copy + delete.
    if (QFile::copy(from, to)) return QFile::remove(from);
    return false;
}

bool copyDirectoryRecursive(const QString& from, const QString& to, QString* error) {
    Q_UNUSED(error);
    QDir src(from);
    if (!src.exists()) return false;
    if (!QDir().mkpath(to)) return false;
    bool ok = true;
    for (const auto& entry : src.entryInfoList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot)) {
        if (!QFile::copy(entry.absoluteFilePath(), to + u'/' + entry.fileName())) ok = false;
    }
    for (const auto& entry :
         src.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
        if (!copyDirectoryRecursive(entry.absoluteFilePath(), to + u'/' + entry.fileName()))
            ok = false;
    }
    return ok;
}

qint64 directorySize(const QString& path) {
    qint64 total = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

qint64 freeDiskSpace(const QString& path) {
    QStorageInfo si(path);
    return si.bytesAvailable();
}

bool pathExists(const QString& path) { return QFileInfo::exists(path); }
bool isFile(const QString& path) { return QFileInfo(path).isFile(); }
bool isDirectory(const QString& path) { return QFileInfo(path).isDir(); }
QString fileNameOf(const QString& path) { return QFileInfo(path).fileName(); }

QString readTextFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll());
}

QByteArray readBinaryFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

QList<DirEntry> listDirectory(const QString& path, const QStringList& nameFilters, bool dirs,
                              bool files) {
    QList<DirEntry> out;
    QDir dir(path);
    if (!dir.exists()) return out;
    QDir::Filters filter = QDir::NoDotAndDotDot | QDir::Hidden;
    if (dirs) filter |= QDir::Dirs;
    if (files) filter |= QDir::Files;
    const auto infos = dir.entryInfoList(nameFilters.isEmpty() ? QStringList() : nameFilters, filter,
                                         QDir::Name | QDir::DirsFirst);
    for (const auto& fi : infos) {
        out.push_back({fi.fileName(), fi.absoluteFilePath(), fi.lastModified(),
                       fi.isDir() ? 0 : fi.size()});
    }
    return out;
}

// -------------------------------------------------------------- hashing ----
namespace {
QString hashFile(const QString& path, QCryptographicHash::Algorithm algo) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(algo);
    char buf[65536];
    qint64 n;
    while ((n = f.read(buf, sizeof(buf))) > 0) hash.addData(QByteArrayView(buf, int(n)));
    return QString::fromLatin1(hash.result().toHex());
}
}  // namespace

QString sha1(const QString& path) { return hashFile(path, QCryptographicHash::Sha1); }
QString sha256(const QString& path) { return hashFile(path, QCryptographicHash::Sha256); }
QString md5(const QString& path) { return hashFile(path, QCryptographicHash::Md5); }
QString sha1Bytes(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex());
}
QString sha256Bytes(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}
QString md5Bytes(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex());
}
bool verifyHash(const QString& path, const QString& expectedSha1) {
    if (expectedSha1.isEmpty()) return true;
    const QString actual = sha1(path);
    return !actual.isEmpty() && QString::compare(actual, expectedSha1, Qt::CaseInsensitive) == 0;
}

// ------------------------------------------------------------------ zip ----
namespace {

constexpr quint32 kLocalHeaderSig = 0x04034b50;
constexpr quint32 kCentralHeaderSig = 0x02014b50;
constexpr quint32 kEndOfCentralSig = 0x06054b50;
constexpr int kMaxZipEntries = 100000;

#pragma pack(push, 1)
struct LocalFileHeader {
    quint32 signature;
    quint16 versionNeeded;
    quint16 flags;
    quint16 method;
    quint16 modTime;
    quint16 modDate;
    quint32 crc;
    quint32 compressedSize;
    quint32 uncompressedSize;
    quint16 nameLength;
    quint16 extraLength;
};
struct CentralFileHeader {
    quint32 signature;
    quint16 versionMadeBy;
    quint16 versionNeeded;
    quint16 flags;
    quint16 method;
    quint16 modTime;
    quint16 modDate;
    quint32 crc;
    quint32 compressedSize;
    quint32 uncompressedSize;
    quint16 nameLength;
    quint16 extraLength;
    quint16 commentLength;
    quint16 diskStart;
    quint16 internalAttrs;
    quint32 externalAttrs;
    quint32 localHeaderOffset;
};
struct EndOfCentral {
    quint32 signature;
    quint16 diskNum;
    quint16 diskCentral;
    quint16 entriesOnDisk;
    quint16 entriesTotal;
    quint32 centralSize;
    quint32 centralOffset;
    quint16 commentLength;
};
#pragma pack(pop)

struct ZipEntry {
    QString name;
    quint16 method;
    quint32 crc;
    quint32 compressedSize;
    quint32 uncompressedSize;
    quint32 localOffset;
};

QList<ZipEntry> parseCentralDirectory(QFile& zip, bool* okOut) {
    QList<ZipEntry> entries;
    bool ok = false;
    if (zip.seek(qMax<qint64>(0, zip.size() - 65536))) {
        const QByteArray tail = zip.read(65536);
        // Find end-of-central signature scanning backwards (zip comment may follow).
        int idx = -1;
        for (int i = tail.size() - 22; i >= 0; --i) {
            if (qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(tail.constData()) + i) ==
                kEndOfCentralSig) {
                idx = i;
                break;
            }
        }
        if (idx >= 0) {
            EndOfCentral eoc;
            memcpy(&eoc, tail.constData() + idx, sizeof(eoc));
            if (eoc.signature == kEndOfCentralSig &&
                eoc.entriesTotal < kMaxZipEntries) {  // defensive bound
                if (zip.seek(eoc.centralOffset)) {
                    ok = true;
                    for (quint16 i = 0; i < eoc.entriesTotal; ++i) {
                        quint32 sig = 0;
                        if (zip.read(reinterpret_cast<char*>(&sig), 4) != 4) {
                            ok = false;
                            break;
                        }
                        if (sig != kCentralHeaderSig) {
                            ok = false;
                            break;
                        }
                        CentralFileHeader cfh;
                        if (zip.read(reinterpret_cast<char*>(&cfh) + 4, sizeof(cfh) - 4) !=
                            sizeof(cfh) - 4) {
                            ok = false;
                            break;
                        }
                        QByteArray name(int(cfh.nameLength), 0);
                        if (zip.read(name.data(), cfh.nameLength) != cfh.nameLength) {
                            ok = false;
                            break;
                        }
                        // Skip extra + comment.
                        if (!zip.seek(zip.pos() + cfh.extraLength + cfh.commentLength)) {
                            ok = false;
                            break;
                        }
                        ZipEntry e;
                        e.name = QString::fromUtf8(name);
                        e.method = cfh.method;
                        e.crc = cfh.crc;
                        e.compressedSize = cfh.compressedSize;
                        e.uncompressedSize = cfh.uncompressedSize;
                        e.localOffset = cfh.localHeaderOffset;
                        if (!e.name.endsWith(u'/')) entries.push_back(e);
                    }
                }
            }
        }
    }
    if (okOut) *okOut = ok && !entries.isEmpty() || ok;
    return entries;
}

QByteArray inflateRaw(const QByteArray& compressed, qint64 uncompressedSize) {
    QByteArray out;
    out.resize(int(uncompressedSize > 0 ? uncompressedSize : compressed.size() * 4 + 64));
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return {};
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(compressed.constData()));
    zs.avail_in = uInt(compressed.size());
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = uInt(out.size());
    const int ret = inflate(&zs, Z_FINISH);
    inflateEnd(&zs);
    if (ret != Z_STREAM_END) return {};
    out.resize(int(zs.total_out));
    return out;
}

bool extractEntry(QFile& zip, const ZipEntry& e, const QString& targetPath, QString* error) {
    LocalFileHeader lfh;
    if (!zip.seek(e.localOffset) ||
        zip.read(reinterpret_cast<char*>(&lfh), sizeof(lfh)) != sizeof(lfh)) {
        if (error) *error = QStringLiteral("Bad local header for %1").arg(e.name);
        return false;
    }
    if (!zip.seek(zip.pos() + lfh.nameLength + lfh.extraLength)) {
        if (error) *error = QStringLiteral("Seek failed for %1").arg(e.name);
        return false;
    }
    QByteArray comp = zip.read(qsizetype(e.compressedSize));
    if (comp.size() != qsizetype(e.compressedSize)) {
        if (error) *error = QStringLiteral("Truncated data for %1").arg(e.name);
        return false;
    }
    QByteArray data;
    if (e.method == 0) {
        data = comp;
    } else if (e.method == 8) {
        data = inflateRaw(comp, e.uncompressedSize);
        if (data.isEmpty() && e.uncompressedSize > 0) {
            if (error) *error = QStringLiteral("Inflate failed for %1").arg(e.name);
            return false;
        }
    } else {
        if (error) *error = QStringLiteral("Unsupported compression method %1 in %2")
                                .arg(e.method)
                                .arg(e.name);
        return false;
    }
    if (::crc32(0L, reinterpret_cast<const Bytef*>(data.constData()), uInt(data.size())) !=
        e.crc) {
        if (error) *error = QStringLiteral("CRC mismatch for %1").arg(e.name);
        return false;
    }
    if (!ensureFilePathExists(targetPath, error)) return false;
    return atomicWrite(targetPath, data, error);
}

QString sanitizeEntryName(const QString& name) {
    // Guard against path traversal ("../", absolute paths, drive letters).
    QString n = name;
    n.replace(u'\\', u'/');
    while (n.startsWith(u'/')) n.remove(0, 1);
    const QStringList parts = n.split(u'/', Qt::KeepEmptyParts);
    QStringList safe;
    for (const QString& p : parts) {
        if (p == u"." || p.isEmpty()) continue;
        if (p == u"..") return {};
        safe.push_back(p);
    }
    return safe.join(u'/');
}

}  // namespace

bool extractZip(const QString& zipPath, const QString& targetDir, QString* error) {
    QFile zip(zipPath);
    if (!zip.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Cannot open %1").arg(zipPath);
        return false;
    }
    bool ok = false;
    const QList<ZipEntry> entries = parseCentralDirectory(zip, &ok);
    if (!ok) {
        if (error) *error = QStringLiteral("Invalid zip central directory in %1").arg(zipPath);
        return false;
    }
    for (const ZipEntry& e : entries) {
        const QString safe = sanitizeEntryName(e.name);
        if (safe.isEmpty()) {
            if (error) *error = QStringLiteral("Unsafe path in zip: %1").arg(e.name);
            return false;
        }
        if (!extractEntry(zip, e, targetDir + u'/' + safe, error)) return false;
    }
    return true;
}

QByteArray readZipEntry(const QString& zipPath, const QString& entryName, bool* ok) {
    if (ok) *ok = false;
    QFile zip(zipPath);
    if (!zip.open(QIODevice::ReadOnly)) return {};
    bool parsed = false;
    const QList<ZipEntry> entries = parseCentralDirectory(zip, &parsed);
    for (const ZipEntry& e : entries) {
        if (e.name == entryName) {
            QString err;
            const QString tmp = QDir::tempPath() + QStringLiteral("/openblock-zipentry-") +
                                QString::number(QCoreApplication::applicationPid()) + u'-' +
                                QString::number(reinterpret_cast<quintptr>(&e), 16);
            if (extractEntry(zip, e, tmp, &err)) {
                QByteArray data = readBinaryFile(tmp);
                QFile::remove(tmp);
                if (ok) *ok = true;
                return data;
            }
            QFile::remove(tmp);
            return {};
        }
    }
    return {};
}

QStringList listZipEntries(const QString& zipPath, bool* ok) {
    if (ok) *ok = false;
    QFile zip(zipPath);
    if (!zip.open(QIODevice::ReadOnly)) return {};
    bool parsed = false;
    const QList<ZipEntry> entries = parseCentralDirectory(zip, &parsed);
    if (ok) *ok = parsed;
    QStringList names;
    for (const ZipEntry& e : entries) names.push_back(e.name);
    return names;
}

bool extractZipEntry(const QString& zipPath, const QString& entryName, const QString& targetPath,
                     QString* error) {
    QFile zip(zipPath);
    if (!zip.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Cannot open %1").arg(zipPath);
        return false;
    }
    bool parsed = false;
    const QList<ZipEntry> entries = parseCentralDirectory(zip, &parsed);
    for (const ZipEntry& e : entries) {
        if (e.name == entryName) return extractEntry(zip, e, targetPath, error);
    }
    if (error) *error = QStringLiteral("Entry %1 not found in %2").arg(entryName, zipPath);
    return false;
}

QString findZipEntry(const QString& zipPath, const QString& fileName, bool* ok) {
    if (ok) *ok = false;
    QFile zip(zipPath);
    if (!zip.open(QIODevice::ReadOnly)) return {};
    bool parsed = false;
    const QList<ZipEntry> entries = parseCentralDirectory(zip, &parsed);
    if (ok) *ok = parsed;
    for (const ZipEntry& e : entries) {
        if (e.name == fileName) return e.name;
        // One top-level folder: "<folder>/<fileName>".
        const int slash = int(e.name.indexOf(u'/'));
        if (slash > 0 && e.name.mid(slash + 1) == fileName) return e.name;
    }
    return {};
}

bool createZipFromDir(const QString& sourceDir, const QString& zipPath, QString* error,
                      const QString& prefix) {
    if (!ensureFilePathExists(zipPath, error)) return false;
    QFile zip(zipPath);
    // ReadWrite: the local headers are patched (crc/sizes) after streaming.
    if (!zip.open(QIODevice::ReadWrite | QIODevice::Truncate)) {
        if (error) *error = QStringLiteral("Cannot create %1").arg(zipPath);
        return false;
    }

    struct Pending {
        QString rel;
        quint32 crc;
        quint32 compSize;
        quint32 uncompSize;
        quint32 offset;
    };
    QList<Pending> pendings;

    QDirIterator it(sourceDir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    const QByteArray pfx = prefix.isEmpty() ? QByteArray() : prefix.toUtf8();

    while (it.hasNext()) {
        it.next();
        const QString abs = it.fileInfo().absoluteFilePath();
        QString rel = QDir(sourceDir).relativeFilePath(abs);
        rel.replace(u'\\', u'/');
const QByteArray nameUtf8 = ((pfx.isEmpty() ? QString() : prefix + QChar(u'/')) + rel).toUtf8();
        if (nameUtf8.size() > 65535) continue;

        QFile src(abs);
        if (!src.open(QIODevice::ReadOnly)) continue;

        Pending p;
        p.rel = rel;
        p.offset = quint32(zip.pos());
        p.uncompSize = quint32(src.size());
        uLong crc = ::crc32(0L, Z_NULL, 0);

        // Local header with placeholder sizes; stream deflate afterwards.
        LocalFileHeader lfh{};
        lfh.signature = kLocalHeaderSig;
        lfh.versionNeeded = 20;
        lfh.flags = 0;
        lfh.method = 8;
        const QDateTime mtime = it.fileInfo().lastModified().toUTC();
        lfh.modTime = quint16((mtime.time().hour() << 11) | (mtime.time().minute() << 5) |
                              (mtime.time().second() / 2));
        lfh.modDate = quint16(((mtime.date().year() - 1980) << 9) | (mtime.date().month() << 5) |
                              mtime.date().day());
        lfh.crc = 0;
        lfh.compressedSize = 0;
        lfh.uncompressedSize = p.uncompSize;
        lfh.nameLength = quint16(nameUtf8.size());
        lfh.extraLength = 0;
        zip.write(reinterpret_cast<const char*>(&lfh), sizeof(lfh));
        zip.write(nameUtf8);

        // Deflate stream.
        z_stream zs{};
        if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) !=
            Z_OK) {
            if (error) *error = QStringLiteral("zlib init failed");
            return false;
        }
        QByteArray inBuf(65536, 0);
        QByteArray outBuf(65536, 0);
        quint32 totalComp = 0;
        qint64 n;
        bool zerr = false;
        while ((n = src.read(inBuf.data(), inBuf.size())) > 0) {
            crc = ::crc32(crc, reinterpret_cast<const Bytef*>(inBuf.constData()), uInt(n));
            zs.next_in = reinterpret_cast<Bytef*>(inBuf.data());
            zs.avail_in = uInt(n);
            do {
                zs.next_out = reinterpret_cast<Bytef*>(outBuf.data());
                zs.avail_out = uInt(outBuf.size());
                const int ret = deflate(&zs, Z_NO_FLUSH);
                if (ret != Z_OK && ret != Z_BUF_ERROR) {
                    zerr = true;
                    break;
                }
                const int have = int(outBuf.size() - zs.avail_out);
                if (have > 0) {
                    zip.write(outBuf.constData(), have);
                    totalComp += quint32(have);
                }
            } while (zs.avail_out == 0);
            if (zerr) break;
        }
        if (!zerr) {
            int ret;
            do {
                zs.next_out = reinterpret_cast<Bytef*>(outBuf.data());
                zs.avail_out = uInt(outBuf.size());
                ret = deflate(&zs, Z_FINISH);
                const int have = int(outBuf.size() - zs.avail_out);
                if (have > 0) {
                    zip.write(outBuf.constData(), have);
                    totalComp += quint32(have);
                }
            } while (ret != Z_STREAM_END);
        }
        deflateEnd(&zs);
        if (zerr) {
            if (error) *error = QStringLiteral("deflate failed for %1").arg(rel);
            return false;
        }
        p.crc = quint32(crc);
        p.compSize = totalComp;
        pendings.push_back(p);
    }

    // Patch local headers with real crc/sizes (the loop seeks around the file; it
    // leaves the file position mid-stream), then write the central directory at the
    // END of the file — otherwise it would overwrite entry data.
    for (const Pending& p : pendings) {
        const QByteArray nameUtf8 = ((pfx.isEmpty() ? QString() : prefix + QChar(u'/')) + p.rel).toUtf8();
        zip.seek(p.offset);
        LocalFileHeader lfh;
        if (zip.read(reinterpret_cast<char*>(&lfh), sizeof(lfh)) == sizeof(lfh)) {
            lfh.crc = p.crc;
            lfh.compressedSize = p.compSize;
            lfh.uncompressedSize = p.uncompSize;
            zip.seek(p.offset);
            zip.write(reinterpret_cast<const char*>(&lfh), sizeof(lfh));
        }
    }
    zip.seek(zip.size());
    const quint32 centralOffset = quint32(zip.pos());
    for (int i = 0; i < pendings.size(); ++i) {
        const Pending p = pendings[i];
        const QString relFull = p.rel;
        const QByteArray nameUtf8 = ((pfx.isEmpty() ? QString() : prefix + QChar(u'/')) + relFull).toUtf8();
        CentralFileHeader cfh{};
        cfh.signature = kCentralHeaderSig;
        cfh.versionMadeBy = 20;
        cfh.versionNeeded = 20;
        cfh.method = 8;
        cfh.crc = p.crc;
        cfh.compressedSize = p.compSize;
        cfh.uncompressedSize = p.uncompSize;
        cfh.nameLength = quint16(nameUtf8.size());
        cfh.localHeaderOffset = p.offset;
        zip.write(reinterpret_cast<const char*>(&cfh), sizeof(cfh));
        zip.write(nameUtf8);
    }
    const quint32 centralSize = quint32(zip.pos()) - centralOffset;

    EndOfCentral eoc{};
    eoc.signature = kEndOfCentralSig;
    eoc.entriesTotal = quint16(pendings.size());
    eoc.entriesOnDisk = eoc.entriesTotal;
    eoc.centralSize = centralSize;
    eoc.centralOffset = centralOffset;
    zip.write(reinterpret_cast<const char*>(&eoc), sizeof(eoc));
    zip.close();
    return true;
}

// ---------------------------------------------------------------- trash ----
bool trashOrDelete(const QString& path) {
#ifdef Q_OS_LINUX
    QProcess gio;
    gio.start(QStringLiteral("gio"), {QStringLiteral("trash"), path});
    if (gio.waitForStarted(1000) && gio.waitForFinished(5000) &&
        gio.exitStatus() == QProcess::NormalExit && gio.exitCode() == 0) {
        return true;
    }
    // XDG trash fallback.
    QString trashRoot = qEnvironmentVariable("XDG_DATA_HOME");
    if (trashRoot.isEmpty()) trashRoot = QDir::homePath() + QStringLiteral("/.local/share");
    const QString filesDir = trashRoot + QStringLiteral("/Trash/files");
    const QString infoDir = trashRoot + QStringLiteral("/Trash/info");
    QDir().mkpath(filesDir);
    QDir().mkpath(infoDir);
    const QString base = QFileInfo(path).fileName();
    QString target = filesDir + u'/' + base;
    int n = 1;
    while (QFileInfo::exists(target)) target = filesDir + QStringLiteral("/%1.%2").arg(base).arg(n++);
    const QString infoTarget =
        infoDir + u'/' + QFileInfo(target).fileName() + QStringLiteral(".trashinfo");
    if (moveFile(path, target)) {
        const QDateTime now = QDateTime::currentDateTime();
        const QString info = QStringLiteral("[Trash Info]\nPath=%1\nDeletionDate=%2\n")
                                 .arg(QString::fromUtf8(QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath())
                                                  .toEncoded()))
                                 .arg(now.toString(QStringLiteral("yyyy-MM-ddThh:mm:ss")));
        atomicWrite(infoTarget, info.toUtf8());
        return true;
    }
    return QFile::remove(path);
#elif defined(Q_OS_WIN)
    // Move to recycle bin via SHFileOperation.
    QString winPath = QDir::toNativeSeparators(path);
    if (!winPath.endsWith(QChar(0))) winPath.append(QChar(0));
    SHFILEOPSTRUCTW op{};
    op.hwnd = nullptr;
    op.wFunc = FO_DELETE;
    op.pFrom = reinterpret_cast<LPCWSTR>(winPath.utf16());
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
    return SHFileOperationW(&op) == 0;
#elif defined(Q_OS_MACOS)
    const QString target = QDir::homePath() + QStringLiteral("/.Trash/") +
                           QFileInfo(path).fileName();
    QDir().mkpath(QDir::homePath() + QStringLiteral("/.Trash"));
    if (moveFile(path, target)) return true;
    return QFile::remove(path);
#else
    return QFile::remove(path);
#endif
}

}  // namespace OpenBlock::FS
