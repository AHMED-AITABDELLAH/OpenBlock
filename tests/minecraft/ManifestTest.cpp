// tests/minecraft/ManifestTest.cpp — manifest parsing against the REAL cached manifest.
#include <QtTest/QtTest>

#include "core/FileSystem.h"
#include "core/Paths.h"
#include "minecraft/Manifest.h"

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::Minecraft;

class ManifestTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void parseRealManifest() {
        const QString fixture = QStringLiteral(OPENBLOCK_FIXTURES_DIR) +
                                QStringLiteral("/versionjson/manifest_v2.json");
        if (!QFileInfo::exists(fixture))
            QSKIP("manifest_v2.json fixture not present in this checkout");
        QFile f(fixture);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString err, latestRelease, latestSnapshot;
        const QList<ManifestVersion> versions =
            MojangManifest::parse(f.readAll(), &err, &latestRelease, &latestSnapshot);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QVERIFY(versions.size() > 500);  // hundreds of versions
        QVERIFY(!latestRelease.isEmpty());
        QVERIFY(!latestSnapshot.isEmpty());

        // Types present and recognized.
        QSet<QString> types;
        for (const ManifestVersion& v : versions) types.insert(v.type);
        QVERIFY(types.contains(QStringLiteral("release")));
        QVERIFY(types.contains(QStringLiteral("snapshot")));
        QVERIFY(types.contains(QStringLiteral("old_beta")));
        QVERIFY(types.contains(QStringLiteral("old_alpha")));
        // v2 manifest entries carry sha1 checksums.
        int withSha = 0;
        for (const ManifestVersion& v : versions)
            if (v.sha1.length() == 40) ++withSha;
        QVERIFY(withSha > versions.size() / 2);
    }

    void staleCacheLookup() {
        // Prime the cache with the real fixture, then versionUrl must find versions
        // from the stale (offline) cache.
        const QString fixture = QStringLiteral(OPENBLOCK_FIXTURES_DIR) +
                                QStringLiteral("/versionjson/manifest_v2.json");
        if (!QFileInfo::exists(fixture))
            QSKIP("manifest_v2.json fixture not present in this checkout");
        QFile f(fixture);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(FS::atomicWrite(Paths::metaCacheDir() +
                                    QStringLiteral("/version_manifest_v2.json"),
                                f.readAll()));
        QVERIFY(!MojangManifest::versionUrl(QStringLiteral("1.20.4")).isEmpty());
        QVERIFY(MojangManifest::versionUrl(QStringLiteral("1.20.4"))
                    .startsWith(QStringLiteral("https://piston-meta.mojang.com/v1/packages/")));
        QVERIFY(!MojangManifest::versionUrl(QStringLiteral("b1.7.3")).isEmpty());
        QVERIFY(MojangManifest::versionsOfType(QStringLiteral("release")).size() > 100);
        QVERIFY(!MojangManifest::latestRelease().isEmpty());
    }

    void malformedManifest() {
        QString err;
        QVERIFY(MojangManifest::parse(QByteArray("nope"), &err).isEmpty());
        QVERIFY(!err.isEmpty());
    }
};

QTEST_MAIN(ManifestTest)
#include "ManifestTest.moc"
