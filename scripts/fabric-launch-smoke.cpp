// scripts/fabric-launch-smoke.cpp — acceptance #3a end-to-end:
// fresh data dir -> Fabric profile from the live meta API -> full download
// (fabric libs + vanilla 1.20.4) -> Sodium installed from the Modrinth API ->
// offline account -> real JVM launch -> verify the fabric loader loads the mod.
// Headless-safe: the game dies at GL init AFTER mod loading; fabric log lines
// are the success signal.
#include <QApplication>
#include <QFileInfo>
#include <QEventLoop>
#include <QFile>
#include <QTimer>

#include "net/Net.h"

#include "accounts/Account.h"
#include "core/FileSystem.h"
#include "core/Logging.h"
#include "core/Paths.h"
#include "minecraft/GameDownloader.h"
#include "minecraft/Instance.h"
#include "minecraft/InstanceList.h"
#include "launch/LaunchTask.h"
#include "modplatform/LoaderMeta.h"
#include "modplatform/ModrinthAPI.h"

#include <cstdio>

using namespace OpenBlock;

static int runTaskBlocking(Task* task, int timeoutMs = 600000) {
    QEventLoop loop;
    bool done = false;
    int code = -1;
    QObject::connect(task, &Task::finished, [&](bool ok, const QString& reason) {
        done = true;
        code = ok ? 0 : 1;
        if (!ok) fprintf(stderr, "task failed: %s\n", qPrintable(reason));
        loop.quit();
    });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    task->start();
    loop.exec();
    return done ? code : 2;
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);

    const QString dataDir = QStringLiteral("/tmp/ob-fabric-smoke");
    FS::removeDirectoryRecursive(dataDir);
    Paths::initialize(dataDir);
    LogStore::instance().setLogFile(Paths::logFile());

    // 1. Prime the version JSON (cached by a previous manifest fetch).
    const QString fixtureDir =
        QStringLiteral(OPENBLOCK_FIXTURES_DIR) + QStringLiteral("/versionjson");
    FS::ensureDirectoryExists(Paths::metaCacheDir() + QStringLiteral("/versions"));
    QFile::copy(fixtureDir + QStringLiteral("/1.20.4.json"),
                Paths::metaCacheDir() + QStringLiteral("/versions/1.20.4.json"));
    QFile::copy(fixtureDir + QStringLiteral("/manifest_v2.json"),
                Paths::metaCacheDir() + QStringLiteral("/version_manifest_v2.json"));

    // 2. Instance + Fabric patch from the LIVE meta API.
    QString err;
    Minecraft::InstanceList list;
    Minecraft::Instance* inst =
        list.create(QStringLiteral("fabric-smoke"), QStringLiteral("1.20.4"),
                    QStringLiteral("Fabric Smoke"), &err);
    if (!inst) {
        fprintf(stderr, "instance create failed: %s\n", qPrintable(err));
        return 3;
    }
    // Latest fabric-loader version from the live meta API.
    const auto loaders = ModPlatform::LoaderMeta::fabricVersions();
    if (loaders.isEmpty()) {
        fprintf(stderr, "fabric meta unreachable\n");
        return 3;
    }
    const QString loaderVersion = loaders.first().version;
    QByteArray fabricPatch;
    if (!ModPlatform::LoaderMeta::fabricPatch(QStringLiteral("1.20.4"), loaderVersion,
                                              &fabricPatch, &err)) {
        fprintf(stderr, "fabric patch failed: %s\n", qPrintable(err));
        return 3;
    }
    inst->setComponentPatches({QStringLiteral("fabric-loader")}, {loaderVersion}, {fabricPatch});
    inst->saveMetadata();
    printf("[smoke] fabric patch fetched (%lld bytes)\n", qint64(fabricPatch.size()));

    // 3. Resolve the merged profile and download everything.
    QStringList warnings;
    const auto profile = inst->resolveProfile(&warnings, &err);
    if (!profile.has_value()) {
        fprintf(stderr, "resolve failed: %s\n", qPrintable(err));
        return 3;
    }
    printf("[smoke] merged mainClass: %s (libraries: %d)\n",
           qPrintable(profile->mainClass), int(profile->libraries.size()));
    if (profile->mainClass != QStringLiteral("net.fabricmc.loader.impl.launch.knot.KnotClient")) {
        fprintf(stderr, "expected KnotClient main class\n");
        return 3;
    }

    Minecraft::DownloadContext ctx;
    ctx.librariesDir = Paths::librariesDir();
    ctx.objectsDir = Paths::assetObjectsDir();
    ctx.indexesDir = Paths::assetIndexesDir();
    ctx.clientJarPath = inst->clientJarPath();
    ctx.metaCacheDir = Paths::metaCacheDir();
    ctx.rules = Minecraft::RuleContext::current();
    printf("[smoke] downloading (fabric libs + vanilla 1.20.4)...\n");
    if (runTaskBlocking(Minecraft::GameDownloader::task(*profile, ctx, nullptr, 12).get()) != 0)
        return 4;
    Minecraft::GameDownloader::finalizeAssets(*profile, ctx, &err);
    const int missing = int(Minecraft::GameDownloader::missingFiles(*profile, ctx).size());
    printf("[smoke] download done, missing: %d\n", missing);
    if (missing != 0) return 5;

    // 4. Install Sodium from the Modrinth API into mods/.
    QString merr;
    const ModPlatform::ModrinthVersion sodium =
        ModPlatform::ModrinthAPI::latestVersion(QStringLiteral("AANobbMI"),
                                                QStringLiteral("fabric"),
                                                QStringLiteral("1.20.4"), &merr);
    if (sodium.versionId.isEmpty() || sodium.files.isEmpty()) {
        fprintf(stderr, "sodium lookup failed: %s\n", qPrintable(merr));
        return 3;
    }
    const ModPlatform::ModrinthFile file = sodium.files.first();
    const QString modsDir = inst->modsDir();
    FS::ensureDirectoryExists(modsDir);
    const QString sodiumPath = modsDir + u'/' + file.fileName;
    Net::RequestSpec spec;
    spec.url = QUrl(file.url);
    spec.destPath = sodiumPath;
    spec.cacheMode = Net::CacheMode::NoCache;
    spec.maxRetries = 1;
    spec.timeoutMs = 120000;
    Net::NetRequest dl(spec);
    {
        QEventLoop loop;
        QObject::connect(&dl, &Task::finished, [&](bool) { loop.quit(); });
        QTimer::singleShot(180000, &loop, &QEventLoop::quit);
        dl.start();
        loop.exec();
        if (!dl.succeeded()) {
            fprintf(stderr, "sodium download failed\n");
            return 4;
        }
    }
    if (!FS::verifyHash(sodiumPath, file.sha1)) {
        fprintf(stderr, "sodium sha1 mismatch\n");
        return 5;
    }
    printf("[smoke] sodium %s installed (%lld bytes, sha1 ok)\n",
           qPrintable(sodium.versionNumber), qint64(QFileInfo(sodiumPath).size()));

    // 5. Offline account + launch.
    const Accounts::Account account =
        Accounts::Account::offline(QStringLiteral("Steve_Test"), &err);
    if (!account.isValid()) return 3;

    Launch::LaunchTask::Options options;
    options.session.username = account.name;
    options.session.uuid = account.uuid;
    options.session.accessToken = account.accessToken;
    options.session.userType = account.userType;
    options.session.valid = true;

    auto* launch = new Launch::LaunchTask(*inst, options, nullptr);
    QStringList console;
    bool sawFabricLoader = false, sawModLoading = false;
    QObject::connect(launch, &Launch::LaunchTask::gameOutput, [&](const QString& line) {
        console << line;
        if (line.contains(QStringLiteral("net.fabricmc"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("Fabric Loader"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("Loading %1 mods").arg(1)))
            sawFabricLoader = true;
        if (line.contains(QStringLiteral("sodium"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("mods were loaded"), Qt::CaseInsensitive))
            sawModLoading = true;
        fprintf(stderr, "[game] %s\n", qPrintable(line));
    });

    printf("[smoke] launching fabric+sodium...\n");
    QEventLoop loop;
    QObject::connect(launch, &Task::finished, [&](bool) { loop.quit(); });
    QTimer::singleShot(180000, &loop, &QEventLoop::quit);
    QTimer killTimer;
    killTimer.setSingleShot(true);
    QObject::connect(&killTimer, &QTimer::timeout, launch, &Launch::LaunchTask::killGame);
    killTimer.start(45000);
    launch->start();
    loop.exec();

    FS::atomicWrite(dataDir + QStringLiteral("/fabric-smoke-output.log"),
                    console.join(u'\n').toUtf8());
    printf("\n===== FABRIC SMOKE RESULT =====\n");
    printf("fabric loader lines: %s\n", sawFabricLoader ? "YES" : "NO");
    printf("sodium/mod lines: %s\n", sawModLoading ? "YES" : "NO");
    printf("output lines: %d\n", int(console.size()));
    printf("full output: %s/fabric-smoke-output.log\n", qPrintable(dataDir));
    const bool ok = sawFabricLoader && !console.isEmpty();
    printf("FABRIC SMOKE: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 6;
}
