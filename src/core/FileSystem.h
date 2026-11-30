// core/FileSystem.h — file utilities: atomic writes, hashing, copy/remove/zip helpers.
#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <functional>

class QIODevice;
class QDir;

namespace OpenBlock::FS {

// ---- Atomic operations -----------------------------------------------------
/// Write bytes to `path` atomically: write to temp file in the same directory,
/// then rename over the target. Returns false (and leaves target untouched) on failure.
bool atomicWrite(const QString& path, const QByteArray& data, QString* error = nullptr);
/// Copy a file atomically (copy to temp, then rename). Works across filesystems.
bool atomicCopy(const QString& from, const QString& to, QString* error = nullptr);

// ---- Basic file ops --------------------------------------------------------
bool ensureDirectoryExists(const QString& path, QString* error = nullptr);
bool ensureFilePathExists(const QString& file, QString* error = nullptr);
bool removeFile(const QString& path);
bool removeDirectoryRecursive(const QString& path);
bool moveFile(const QString& from, const QString& to);
/// Deep copy of a directory (returns false on any failure; best effort).
bool copyDirectoryRecursive(const QString& from, const QString& to,
                            QString* error = nullptr);
qint64 directorySize(const QString& path);
qint64 freeDiskSpace(const QString& path);
bool pathExists(const QString& path);
bool isFile(const QString& path);
bool isDirectory(const QString& path);
/// Name of the file with extension, without leading directories.
QString fileNameOf(const QString& path);
/// Read a small text file (empty on failure).
QString readTextFile(const QString& path);
QByteArray readBinaryFile(const QString& path);

// ---- Enumeration -----------------------------------------------------------
struct DirEntry {
    QString name;
    QString path;
    QDateTime mtime;
    qint64 size = 0;
};
QList<DirEntry> listDirectory(const QString& path, const QStringList& nameFilters = {},
                              bool dirs = true, bool files = true);

// ---- Hashing ---------------------------------------------------------------
QString sha1(const QString& path);              // empty on error
QString sha256(const QString& path);
QString md5(const QString& path);
QString sha1Bytes(const QByteArray& data);
QString sha256Bytes(const QByteArray& data);
QString md5Bytes(const QByteArray& data);
bool verifyHash(const QString& path, const QString& expectedSha1);

// ---- Zip support (uses miniz-style zip via zlib) ---------------------------
/// Extract `zipPath` into `targetDir`. Returns list of extracted entries on success.
bool extractZip(const QString& zipPath, const QString& targetDir, QString* error = nullptr);
/// Create a zip at `zipPath` containing the directory `sourceDir` (recursively).
/// `prefix` is stripped from entry paths (e.g. the instance folder name).
bool createZipFromDir(const QString& sourceDir, const QString& zipPath, QString* error = nullptr,
                      const QString& prefix = {});
/// Extract a single file from a zip by name into memory. Names match zip entries ("/" sep).
QByteArray readZipEntry(const QString& zipPath, const QString& entryName, bool* ok = nullptr);
/// List entries of a zip archive.
QStringList listZipEntries(const QString& zipPath, bool* ok = nullptr);
/// Extract one entry to a file path.
bool extractZipEntry(const QString& zipPath, const QString& entryName, const QString& targetPath,
                     QString* error = nullptr);

/// Find an entry by file name at the zip root OR under a single top-level folder
/// (returns the full entry name; empty when absent).
QString findZipEntry(const QString& zipPath, const QString& fileName, bool* ok = nullptr);

/// Move a file to the OS trash where possible (Linux: XDG trash via `gio`/direct rename),
/// falls back to permanent delete.
bool trashOrDelete(const QString& path);

}  // namespace OpenBlock::FS
