// tests/minecraft/GameDownloaderTest.cpp — REAL downloads from Mojang endpoints:
// downloads 1.20.4 completely (client jar, libraries, assets) with hash verification,
// then proves the offline path (missingFiles empty → no network needed).
#include <QtTest/QtTest>

#include "core/FileSystem.h"
#include "core/Paths.h"
#include "minecraft/GameDownloader.h"
#include "minecraft/Manifest.h"
#include "minecraft/VersionFile.h"
#include "net/Net.h"

#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>

using namespace OpenBlock;
using namespace OpenBlock::Minecraft;

class GameDownloaderTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    void runTask(Task* task, bool* ok, QString* reason = nullptr, int timeoutMs = 900000) {
        QEventLoop loop;
        QObject::connect(task, &Task::finished, this,
                         [&](bool success, const QString& r) {
                             if (ok) *ok = success;
                             if (reason) *reason = r;
                             loop.quit();
                         });
        QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
        task->start();
        loop.exec();
    }

   private slots:
    void initTestCase() {
        Paths::initialize(m_dir.path());
        // Prime the meta cache with the real fixture so no manifest fetch is needed.
        QVERIFY(FS::atomicWrite(
            Paths::metaCacheDir() + QStringLiteral("/versions/1.20.4.json"),
            FS::readBinaryFile(QStringLiteral(OPENBLOCK_FIXTURES_DIR) +
                               QStringLiteral("/versionjson/1.20.4.json"))));
    }

    void download1204Fully() {
        // Build the profile.
        const QString json =
            FS::readTextFile(Paths::metaCacheDir() + QStringLiteral("/versions/1.20.4.json"));
        const auto base = VersionFile::parse(json.toUtf8());
        QVERIFY(base.has_value());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {});

        DownloadContext ctx;
        ctx.librariesDir = Paths::librariesDir();
        ctx.objectsDir = Paths::assetObjectsDir();
        ctx.indexesDir = Paths::assetIndexesDir();
        ctx.clientJarPath = Paths::instanceDir("dl-test") + QStringLiteral("/minecraft/client.jar");
        ctx.metaCacheDir = Paths::metaCacheDir();
        ctx.rules = RuleContext::current();

        // Preflight: client jar + libraries + asset index + logging config missing
        // (assets are enumerated by the download task after the index is fetched).
        const QList<GameDownloader::MissingFile> before = GameDownloader::missingFiles(profile, ctx);
        QVERIFY(before.size() > 50);  // client + ~80 libraries + index + logging config
        bool hasClient = false, hasIndex = false;
        for (const auto& f : before) {
            if (f.destPath == ctx.clientJarPath) hasClient = true;
            if (f.destPath.endsWith(QStringLiteral(".json")) && f.destPath.contains(Paths::assetIndexesDir())) hasIndex = true;
        }
        QVERIFY(hasClient);
        QVERIFY(hasIndex);

        // Disk space sanity before the big download.
        QVERIFY(GameDownloader::checkDiskSpace(Paths::root(), 700LL * 1024 * 1024));

        // Download EVERYTHING (real network, real hashes).
        DownloadSummary summary;
        TaskPtr task = GameDownloader::task(profile, ctx, &summary, 12);
        QVERIFY(task != nullptr);
        bool ok = false;
        QString reason;
        runTask(task.get(), &ok, &reason);
        QVERIFY2(ok, qPrintable(reason));

        // Client jar verified by SHA-1.
        QVERIFY(FS::verifyHash(ctx.clientJarPath, profile.clientDownload.sha1));
        // Asset index stored.
        // The index file name follows the profile's assetIndex id (the fixture's
        // 1.20.4 index id is "12"), never a hard-coded value.
        const QString indexId = profile.assetIndex.id;
        QVERIFY(!indexId.isEmpty());
        QVERIFY(FS::isFile(ctx.indexesDir + u'/' + indexId + QStringLiteral(".json")));
        // Assets: objects store populated (sample check of 20 random-ish entries).
        const AssetIndex index =
            AssetIndex::parse(FS::readBinaryFile(ctx.indexesDir + u'/' + indexId +
                                                 QStringLiteral(".json")));
        QVERIFY(index.objects.size() > 3000);
        int checked = 0;
        for (auto it = index.objects.begin(); it != index.objects.end() && checked < 20; ++it) {
            QVERIFY(FS::verifyHash(AssetIndex::objectPath(ctx.objectsDir, it.value().hash),
                                   it.value().hash));
            ++checked;
        }

        // After the full download: nothing missing (offline-ready).
        const QList<GameDownloader::MissingFile> after = GameDownloader::missingFiles(profile, ctx);
        QVERIFY2(after.isEmpty(),
                 qPrintable(QStringLiteral("%1 files still missing, e.g. %2")
                                .arg(after.size())
                                .arg(after.isEmpty() ? QString() : after.first().destPath)));

        // Second download run: everything up to date → fast success, nothing fetched.
        DownloadSummary summary2;
        TaskPtr task2 = GameDownloader::task(profile, ctx, &summary2, 8);
        bool ok2 = false;
        QString reason2;
        runTask(task2.get(), &ok2, &reason2);
        QVERIFY2(ok2, qPrintable(reason2));
    }

    void hashCorruptionDetectedAndRepaired() {
        // Corrupt the client jar → missingFiles must flag it → repair re-downloads.
        const QString json =
            FS::readTextFile(Paths::metaCacheDir() + QStringLiteral("/versions/1.20.4.json"));
        const auto base = VersionFile::parse(json.toUtf8());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {});
        DownloadContext ctx;
        ctx.librariesDir = Paths::librariesDir();
        ctx.objectsDir = Paths::assetObjectsDir();
        ctx.indexesDir = Paths::assetIndexesDir();
        ctx.clientJarPath = Paths::instanceDir("dl-test") + QStringLiteral("/minecraft/client.jar");
        ctx.metaCacheDir = Paths::metaCacheDir();
        ctx.rules = RuleContext::current();

        // Ensure the client jar exists (download if a previous test didn't run).
        if (!FS::isFile(ctx.clientJarPath)) {
            bool ok = false;
            QString reason;
            runTask(GameDownloader::task(profile, ctx, nullptr, 8).get(), &ok, &reason);
            QVERIFY2(ok, qPrintable(reason));
        }
        // Corrupt the client jar in place.
        QByteArray jar = FS::readBinaryFile(ctx.clientJarPath);
        QVERIFY(!jar.isEmpty());
        jar[100] = char(jar[100] ^ 0xff);
        QVERIFY(FS::atomicWrite(ctx.clientJarPath, jar));
        QVERIFY(!FS::verifyHash(ctx.clientJarPath, profile.clientDownload.sha1));

        // Detected.
        const QList<GameDownloader::MissingFile> missing =
            GameDownloader::missingFiles(profile, ctx);
        bool hasClient = false;
        for (const auto& f : missing)
            if (f.destPath == ctx.clientJarPath) hasClient = true;
        QVERIFY(hasClient);

        // Repair via download task.
        bool ok = false;
        QString reason;
        runTask(GameDownloader::task(profile, ctx, nullptr, 8).get(), &ok, &reason);
        QVERIFY2(ok, qPrintable(reason));
        QVERIFY(FS::verifyHash(ctx.clientJarPath, profile.clientDownload.sha1));
    }

    void virtualAssetsLayoutForLegacy() {
        // Use a small synthetic legacy index to prove virtual mapping works.
        const QByteArray indexJson = R"({
            "id": "legacy-test", "virtual": true,
            "objects": {"resources/x.png": {"hash": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "size": 4}}
        })";
        const AssetIndex idx = AssetIndex::parse(indexJson);
        QVERIFY(idx.virtualAssets);
        // (Object not downloaded — mapping skips missing files gracefully.)
        const QString virtualDir = Paths::assetVirtualDir() + QStringLiteral("/legacy-test");
        const int mapped =
            AssetIndex::buildVirtualLayout(idx, Paths::assetObjectsDir(), virtualDir);
        QCOMPARE(mapped, 0);  // object absent → nothing mapped, no crash
    }
};

QTEST_MAIN(GameDownloaderTest)
#include "GameDownloaderTest.moc"
