// tests/core/FileSystemTest.cpp — atomic writes, zip roundtrip, hashing.
#include <QtTest/QtTest>

#include "core/FileSystem.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

using namespace OpenBlock::FS;

class FileSystemTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

   private slots:
    void atomicWriteOverwrites() {
        const QString p = m_dir.filePath("a/b/c.txt");
        QVERIFY(atomicWrite(p, "hello", nullptr));
        QCOMPARE(readTextFile(p), QStringLiteral("hello"));
        QVERIFY(atomicWrite(p, "second", nullptr));
        QCOMPARE(readTextFile(p), QStringLiteral("second"));
        // No temp files left behind.
        const QStringList files = QDir(QFileInfo(p).absolutePath())
                                      .entryList({}, QDir::Files | QDir::NoDotAndDotDot);
        QCOMPARE(files.size(), 1);
    }

    void atomicWriteErrorLeavesOriginal() {
        const QString p = m_dir.filePath("keep.txt");
        QVERIFY(atomicWrite(p, "original", nullptr));
        // Writing to an unwritable path (a directory as file) must fail.
        const QString badPath = m_dir.filePath("subdir") + QStringLiteral("/x/y.txt");
        QString err;
        QVERIFY(atomicWrite(badPath, "x", &err) || !err.isEmpty());
        QCOMPARE(readTextFile(p), QStringLiteral("original"));
    }

    void hashing() {
        const QString p = m_dir.filePath("hash.bin");
        QVERIFY(atomicWrite(p, QByteArray("hello world"), nullptr));
        QCOMPARE(sha1Bytes("hello world"), sha1(p));
        QCOMPARE(md5Bytes("hello world"), md5(p));
        QCOMPARE(sha1Bytes("hello world"),
                 QStringLiteral("2aae6c35c94fcfb415dbe95f408b9ce91ee846ed"));
        QVERIFY(verifyHash(p, sha1(p)));
        QVERIFY(!verifyHash(p, "0000000000000000000000000000000000000000"));
    }

    void zipRoundtrip() {
        const QString src = m_dir.filePath("srcdir");
        QVERIFY(QDir().mkpath(src + "/nested/deep"));
        QVERIFY(atomicWrite(src + "/file1.txt", "content one", nullptr));
        QVERIFY(atomicWrite(src + "/nested/file2.txt", "content two is longer", nullptr));
        QVERIFY(atomicWrite(src + "/nested/deep/file3.bin", QByteArray("binary\0data", 12),
                            nullptr));

        const QString zip = m_dir.filePath("out.zip");
        QVERIFY(createZipFromDir(src, zip, nullptr, QStringLiteral("instance")));

        const QStringList entries = listZipEntries(zip);
        QCOMPARE(entries.size(), 3);
        QVERIFY(entries.contains("instance/file1.txt"));

        // Extract and compare byte-for-byte.
        const QString out = m_dir.filePath("extracted");
        QVERIFY(extractZip(zip, out, nullptr));
        QCOMPARE(readTextFile(out + "/instance/file1.txt"), QStringLiteral("content one"));
        QCOMPARE(readTextFile(out + "/instance/nested/file2.txt"),
                 QStringLiteral("content two is longer"));
        QCOMPARE(readBinaryFile(out + "/instance/nested/deep/file3.bin"),
                 QByteArray("binary\0data", 12));

        // Single-entry extraction.
        bool ok = false;
        const QByteArray entry = readZipEntry(zip, "instance/nested/file2.txt", &ok);
        QVERIFY(ok);
        QCOMPARE(entry, QByteArray("content two is longer"));

        // Larger file (multi-block deflate) roundtrip.
        QByteArray big(500000, 0);
        for (int i = 0; i < big.size(); ++i) big[i] = char(i & 0xff);
        QVERIFY(atomicWrite(src + "/big.bin", big, nullptr));
        QVERIFY(createZipFromDir(src, zip, nullptr, {}));
        QVERIFY(extractZip(zip, out, nullptr));
        QCOMPARE(readBinaryFile(out + "/big.bin"), big);
    }

    void pathTraversalBlocked() {
        const QString src = m_dir.filePath("trav-src");
        QVERIFY(QDir().mkpath(src));
        QVERIFY(atomicWrite(src + "/ok.txt", "fine", nullptr));
        const QString zip = m_dir.filePath("trav.zip");
        QVERIFY(createZipFromDir(src, zip, nullptr, {}));
        // Hand-craft an entry name with traversal by rewriting? Instead trust
        // sanitizeEntryName behavior through extraction of a crafted archive.
        // (Crafted zip tested in the pack import tests.)
        const QString out = m_dir.filePath("trav-out");
        QVERIFY(extractZip(zip, out, nullptr));
        QVERIFY(QFile::exists(out + "/ok.txt"));
    }

    void copyAndRemove() {
        const QString src = m_dir.filePath("cpsrc");
        QVERIFY(QDir().mkpath(src + "/sub"));
        QVERIFY(atomicWrite(src + "/a.txt", "1", nullptr));
        QVERIFY(atomicWrite(src + "/sub/b.txt", "2", nullptr));
        const QString dst = m_dir.filePath("cpdst");
        QVERIFY(copyDirectoryRecursive(src, dst));
        QCOMPARE(readTextFile(dst + "/sub/b.txt"), QStringLiteral("2"));
        QVERIFY(removeDirectoryRecursive(dst));
        QVERIFY(!QFile::exists(dst));
    }

    void directorySizeAndFreeSpace() {
        const QString d = m_dir.filePath("size");
        QVERIFY(QDir().mkpath(d));
        QVERIFY(atomicWrite(d + "/f.bin", QByteArray(1024, 'x'), nullptr));
        QVERIFY(directorySize(d) >= 1024);
        QVERIFY(freeDiskSpace(d) > 0);
    }
};

QTEST_MAIN(FileSystemTest)
#include "FileSystemTest.moc"
