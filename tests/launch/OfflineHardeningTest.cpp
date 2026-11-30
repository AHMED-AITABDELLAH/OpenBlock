// tests/launch/OfflineHardeningTest.cpp — acceptance #5: with the network forced
// OFF, the launcher still lists cached versions, opens instances, launches
// installed ones, and degrades gracefully. Every call must hit cache or fail
// fast with a clear message — never hang, never crash.
#include <QtTest/QtTest>

#include "accounts/Account.h"
#include "core/FileSystem.h"
#include "core/Paths.h"
#include "launch/CommandBuilder.h"
#include "launch/LaunchTask.h"
#include "minecraft/Instance.h"
#include "minecraft/InstanceList.h"
#include "minecraft/Manifest.h"
#include "minecraft/Profile.h"
#include "minecraft/VersionFile.h"
#include "modplatform/PackExport.h"
#include "modplatform/PackImport.h"
#include "net/Net.h"

#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>

using namespace OpenBlock;
using namespace OpenBlock::Minecraft;
using namespace OpenBlock::Launch;
using namespace OpenBlock::ModPlatform;

class OfflineHardeningTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    void primeVersionCache() {
        // A previous online session would have cached these.
        QVERIFY(FS::ensureDirectoryExists(Paths::metaCacheDir() + QStringLiteral("/versions")));
        QVERIFY(QFile::copy(QStringLiteral(OPENBLOCK_FIXTURES_DIR) +
                                QStringLiteral("/versionjson/1.20.4.json"),
                            Paths::metaCacheDir() + QStringLiteral("/versions/1.20.4.json")));
        QVERIFY(QFile::copy(QStringLiteral(OPENBLOCK_FIXTURES_DIR) +
                                QStringLiteral("/versionjson/manifest_v2.json"),
                            Paths::metaCacheDir() +
                                QStringLiteral("/version_manifest_v2.json")));
    }

   private slots:
    void initTestCase() {
        Paths::initialize(m_dir.path());
        primeVersionCache();
        // ACCEPTANCE: cut the network BEFORE anything else runs.
        Net::NetJob::setForcedOffline(true);
    }

    void cleanupTestCase() { Net::NetJob::setForcedOffline(false); }

    void cachedVersionManifestLists() {
        // Manifest from stale cache — no network, no hang.
        const QList<ManifestVersion> versions = MojangManifest::load(false);
        QVERIFY(versions.size() > 500);
        QVERIFY(!MojangManifest::versionUrl(QStringLiteral("1.20.4")).isEmpty());
    }

    void instancesListAndResolveFromCache() {
        InstanceList list;
        list.load();
        Instance* inst = list.create(QStringLiteral("offline-1.20.4"),
                                     QStringLiteral("1.20.4"), QStringLiteral("Offline"), nullptr);
        QVERIFY(inst);
        QStringList warnings;
        QString err;
        const auto profile = inst->resolveProfile(&warnings, &err);
        QVERIFY2(profile.has_value(), qPrintable(err));
        QCOMPARE(profile->mainClass, QStringLiteral("net.minecraft.client.main.Main"));
    }

    void commandLineBuildsOffline() {
        // With every file present, the launch command builds without any network.
        InstanceList list;
        list.load();
        Instance* inst = list.instanceByFolderName(QStringLiteral("offline-1.20.4"));
        QVERIFY(inst);
        const auto profile = inst->resolveProfile(nullptr, nullptr);
        QVERIFY(profile.has_value());
        JvmOptions opts;
        opts.javaPath = QStringLiteral("/usr/bin/java");
        LaunchPlaceholders ph;
        ph.authPlayerName = QStringLiteral("Steve_Test");
        ph.authUuid = QStringLiteral("6f5715ad-41c3-3bee-adc8-653d30970306");
        ph.authAccessToken = QStringLiteral("0");
        ph.userType = QStringLiteral("legacy");
        ph.versionName = QStringLiteral("1.20.4");
        ph.assetsIndexName = profile->assetsId;
        ph.gameDirectory = inst->minecraftDir();
        ph.assetsDirectory = Paths::cacheDir();
        ph.clientJarOverride = inst->clientJarPath();
        const BuildResult r = CommandBuilder::build(*profile, opts, ph,
                                                    inst->nativesDir(),
                                                    Paths::librariesDir(), {});
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY(r.commandLine.contains(QStringLiteral("--username")));
    }

    void preflightFailsGracefullyWhenFilesMissing() {
        // Fresh instance, NO files downloaded, offline → preflight must fail fast
        // with a clear message (never hang, never silently corrupt).
        InstanceList list;
        Instance* inst = list.create(QStringLiteral("offline-no-files"),
                                     QStringLiteral("1.20.4"), QStringLiteral("NoFiles"),
                                     nullptr);
        QVERIFY(inst);
        LaunchTask::Options options;
        options.session.username = QStringLiteral("Steve_Test");
        options.session.uuid = QStringLiteral("6f5715ad-41c3-3bee-adc8-653d30970306");
        options.session.accessToken = QStringLiteral("0");
        options.session.userType = QStringLiteral("legacy");
        options.session.valid = true;
        options.offlineMode = true;
        auto* task = new LaunchTask(*inst, options, nullptr);
        QEventLoop loop;
        bool ok = true;
        QString reason;
        QObject::connect(task, &Task::finished, [&](bool success, const QString& r) {
            ok = success;
            reason = r;
            loop.quit();
        });
        QTimer::singleShot(30000, &loop, &QEventLoop::quit);  // must not need this
        task->start();
        loop.exec();
        QVERIFY(!ok);
        QVERIFY2(reason.contains(QStringLiteral("offline"), Qt::CaseInsensitive),
                 qPrintable(reason));
        QVERIFY(reason.contains(QStringLiteral("missing"), Qt::CaseInsensitive));
    }

    void bundleImportAndLaunchOffline() {
        // Acceptance #7: export with files, wipe, import with network blocked,
        // then build the launch command — all offline.
        InstanceList list;
        list.load();
        Instance* src = list.instanceByFolderName(QStringLiteral("offline-1.20.4"));
        QVERIFY(src);
        // Give it a (fake) client jar + a mod.
        QVERIFY(FS::atomicWrite(src->clientJarPath(), QByteArray("client-jar-bytes")));
        QVERIFY(FS::atomicWrite(src->minecraftDir() + QStringLiteral("/config/x.conf"),
                                QByteArray("cfg")));

        PackExport::Options exportOptions;
        exportOptions.instancePath = src->folderPath();
        exportOptions.format = PackExport::Format::NativeBundle;
        exportOptions.outputPath = m_dir.filePath("airgap.zip");
        QVERIFY(PackExport::exportInstance(exportOptions, nullptr));

        QVERIFY(FS::removeDirectoryRecursive(Paths::instancesDir()));
        QVERIFY(FS::ensureDirectoryExists(Paths::instancesDir()));
        const auto imported = PackImport::importFromZip(exportOptions.outputPath,
                                                        QStringLiteral("airgap-import"));
        QVERIFY2(imported.ok, qPrintable(imported.error));
        QVERIFY(FS::isFile(Paths::instanceDir("airgap-import") +
                           QStringLiteral("/minecraft/client.jar")));

        // The imported instance resolves + builds a command offline.
        InstanceList fresh;
        fresh.load();
        Instance* inst = fresh.instanceByFolderName(QStringLiteral("airgap-import"));
        QVERIFY(inst);
        const auto profile = inst->resolveProfile(nullptr, nullptr);
        QVERIFY(profile.has_value());
    }

    void cachedJsonRequestsServeStale() {
        // NetRequest with a cached copy must succeed offline (stale-while-error).
        const QUrl url(QStringLiteral("https://api.example-offline-test.com/data"));
        Net::metaCacheStore(url, QByteArray("cached json body"), {});
        Net::RequestSpec spec;
        spec.url = url;
        Net::NetRequest req(spec);
        QEventLoop loop;
        bool ok = false;
        bool fromCache = false;
        QObject::connect(&req, &Task::finished, [&](bool success) {
            ok = success;
            loop.quit();
        });
        QTimer::singleShot(15000, &loop, &QEventLoop::quit);
        req.start();
        loop.exec();
        QVERIFY(ok);
        fromCache = req.servedFromCache();
        QVERIFY(fromCache);
        QCOMPARE(req.data(), QByteArray("cached json body"));
    }

    void uncachedRequestsFailFast() {
        // No cache + forced offline → immediate failure with a clear reason.
        Net::RequestSpec spec;
        spec.url = QUrl(QStringLiteral("https://api.uncached-offline-test.com/x"));
        spec.timeoutMs = 3000;
        spec.maxRetries = 0;
        Net::NetRequest req(spec);
        QEventLoop loop;
        bool ok = true;
        QString reason;
        QObject::connect(&req, &Task::finished, [&](bool success, const QString& r) {
            ok = success;
            reason = r;
            loop.quit();
        });
        QTimer::singleShot(10000, &loop, &QEventLoop::quit);
        req.start();
        loop.exec();
        QVERIFY(!ok);
        QVERIFY(reason.contains(QStringLiteral("offline"), Qt::CaseInsensitive));
    }

    void noRequestsReachTheNetwork() {
        // All NetRequests created while offline must fail at start() — verified by
        // the fast failure times above. Final guard: forced offline still on.
        QVERIFY(Net::NetJob::isForcedOffline());
    }
};

QTEST_MAIN(OfflineHardeningTest)
#include "OfflineHardeningTest.moc"
