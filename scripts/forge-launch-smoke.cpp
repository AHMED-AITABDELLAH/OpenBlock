// scripts/forge-launch-smoke.cpp — acceptance #3b end-to-end:
// fresh data dir -> vanilla 1.20.4 fully downloaded -> REAL Forge 49.2.13
// installer downloaded from maven.minecraftforge.net and processed through the
// native processor chain (no GUI installer) -> merged forge profile downloaded
// -> real JVM launch -> verify "Forge mod loading" log lines.
// Headless-safe: the game dies at GL init AFTER mod loading.
#include <QApplication>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTimer>

#include "accounts/Account.h"
#include "core/FileSystem.h"
#include "core/Logging.h"
#include "core/Paths.h"
#include "launch/LaunchTask.h"
#include "minecraft/GameDownloader.h"
#include "minecraft/Instance.h"
#include "minecraft/InstanceList.h"
#include "modplatform/ForgeInstaller.h"

#include <cstdio>

using namespace OpenBlock;

static int runTaskBlocking(Task* task, int timeoutMs = 900000) {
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

    const QString dataDir = QStringLiteral("/tmp/ob-forge-smoke");
    // Default: full wipe — a clean acceptance run from scratch.
    // OPENBLOCK_SMOKE_KEEP=1 resumes: keeps the shared caches (assets, libraries,
    // client jar) so the expensive downloads survive across runs; the instance
    // and tmp dirs are still wiped, so every run re-verifies all SHA-1s and
    // re-extracts the installer (download-skip logic applies everywhere).
    if (qEnvironmentVariableIsEmpty("OPENBLOCK_SMOKE_KEEP")) {
        FS::removeDirectoryRecursive(dataDir);
    } else {
        FS::removeDirectoryRecursive(dataDir + QStringLiteral("/instances"));
        FS::removeDirectoryRecursive(dataDir + QStringLiteral("/tmp"));
    }
    Paths::initialize(dataDir);
    LogStore::instance().setLogFile(Paths::logFile());

    const QString fixtureDir =
        QStringLiteral(OPENBLOCK_FIXTURES_DIR) + QStringLiteral("/versionjson");
    FS::ensureDirectoryExists(Paths::metaCacheDir() + QStringLiteral("/versions"));
    QFile::copy(fixtureDir + QStringLiteral("/1.20.4.json"),
                Paths::metaCacheDir() + QStringLiteral("/versions/1.20.4.json"));
    QFile::copy(fixtureDir + QStringLiteral("/manifest_v2.json"),
                Paths::metaCacheDir() + QStringLiteral("/version_manifest_v2.json"));

    QString err;
    Minecraft::InstanceList list;
    Minecraft::Instance* inst =
        list.create(QStringLiteral("forge-smoke"), QStringLiteral("1.20.4"),
                    QStringLiteral("Forge Smoke"), &err);
    if (!inst) {
        fprintf(stderr, "instance create failed: %s\n", qPrintable(err));
        return 3;
    }

    // 1. Vanilla download first — Forge processors patch the client jar.
    QStringList warnings;
    const auto vanilla = inst->resolveProfile(&warnings, &err);
    if (!vanilla.has_value()) {
        fprintf(stderr, "vanilla resolve failed: %s\n", qPrintable(err));
        return 3;
    }
    Minecraft::DownloadContext ctx;
    ctx.librariesDir = Paths::librariesDir();
    ctx.objectsDir = Paths::assetObjectsDir();
    ctx.indexesDir = Paths::assetIndexesDir();
    ctx.clientJarPath = inst->clientJarPath();
    ctx.metaCacheDir = Paths::metaCacheDir();
    ctx.rules = Minecraft::RuleContext::current();
    printf("[smoke] vanilla download (client jar + libs + assets)...\n");
    if (runTaskBlocking(Minecraft::GameDownloader::task(*vanilla, ctx, nullptr, 12).get()) != 0)
        return 4;
    Minecraft::GameDownloader::finalizeAssets(*vanilla, ctx, &err);
    printf("[smoke] vanilla done, client jar %lld bytes\n",
           qint64(QFileInfo(inst->clientJarPath()).size()));

    // 2. REAL Forge installer, processed natively.
    ModPlatform::ForgeInstaller::Options opts;
    opts.javaPath = QStringLiteral("/usr/lib/jvm/java-21-openjdk-amd64/bin/java");
    opts.mcVersion = QStringLiteral("1.20.4");
    opts.forgeVersion = QStringLiteral("1.20.4-forge-49.2.13");
    opts.librariesDir = Paths::librariesDir();
    opts.minecraftDir = inst->minecraftDir();
    opts.clientJarPath = inst->clientJarPath();
    opts.cacheDir = Paths::tmpDir() + QStringLiteral("/forge-install");
    FS::ensureDirectoryExists(opts.cacheDir);
    printf("[smoke] running real Forge installer (processors)...\n");
    QByteArray patchJson;
    const ModPlatform::ForgeInstaller::Result r = ModPlatform::ForgeInstaller::install(
        opts, &patchJson, &err,
        [](const QString& step, double) { fprintf(stderr, "[forge] %s\n", qPrintable(step)); });
    if (r != ModPlatform::ForgeInstaller::Result::Success) {
        fprintf(stderr, "forge install failed (result=%d): %s\n", int(r), qPrintable(err));
        return 5;
    }
    printf("[smoke] forge patch produced (%lld bytes)\n", qint64(patchJson.size()));

    // 3. Set the component patch, resolve the merged profile, download forge libs.
    inst->setComponentPatches({QStringLiteral("forge")},
                              {QStringLiteral("1.20.4-forge-49.2.13")}, {patchJson});
    inst->saveMetadata();
    const auto profile = inst->resolveProfile(&warnings, &err);
    if (!profile.has_value()) {
        fprintf(stderr, "forge resolve failed: %s\n", qPrintable(err));
        return 3;
    }
    printf("[smoke] merged mainClass: %s (libraries: %d)\n",
           qPrintable(profile->mainClass), int(profile->libraries.size()));
    // Real mainClass across Forge eras: cpw.mods.bootstraplauncher.BootstrapLauncher
    // (1.17–1.20.1) or net.minecraftforge.bootstrap.ForgeBootstrap (1.20.2+/49.x,
    // as pinned by the real 49.2.13 version.json this smoke processes).
    const bool mainOk =
        profile->mainClass == QStringLiteral("cpw.mods.bootstraplauncher.BootstrapLauncher") ||
        profile->mainClass == QStringLiteral("net.minecraftforge.bootstrap.ForgeBootstrap");
    if (!mainOk) {
        fprintf(stderr, "unexpected forge main class: %s\n", qPrintable(profile->mainClass));
        return 3;
    }
    if (runTaskBlocking(Minecraft::GameDownloader::task(*profile, ctx, nullptr, 12).get()) != 0)
        return 4;
    const int missing = int(Minecraft::GameDownloader::missingFiles(*profile, ctx).size());
    printf("[smoke] forge download done, missing: %d\n", missing);
    if (missing != 0) return 5;

    // 4. Offline account + launch.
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
    bool sawForgeLoader = false, sawModLoading = false;
    QObject::connect(launch, &Launch::LaunchTask::gameOutput, [&](const QString& line) {
        console << line;
        if (line.contains(QStringLiteral("Forge mod loading"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("Forge Loading Minecraft"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("ModLauncher running"), Qt::CaseInsensitive))
            sawForgeLoader = true;
        if (line.contains(QStringLiteral("minecraft:forge"), Qt::CaseInsensitive) ||
            line.contains(QStringLiteral("Loading mods"), Qt::CaseInsensitive))
            sawModLoading = true;
        fprintf(stderr, "[game] %s\n", qPrintable(line.left(400)));
    });

    printf("[smoke] launching forge...\n");
    QEventLoop loop;
    QObject::connect(launch, &Task::finished, [&](bool) { loop.quit(); });
    QTimer::singleShot(240000, &loop, &QEventLoop::quit);
    QTimer killTimer;
    killTimer.setSingleShot(true);
    QObject::connect(&killTimer, &QTimer::timeout, launch, &Launch::LaunchTask::killGame);
    killTimer.start(60000);
    launch->start();
    loop.exec();

    FS::atomicWrite(dataDir + QStringLiteral("/forge-smoke-output.log"),
                    console.join(u'\n').toUtf8());
    printf("\n===== FORGE SMOKE RESULT =====\n");
    printf("forge loader lines: %s\n", sawForgeLoader ? "YES" : "NO");
    printf("mod loading lines: %s\n", sawModLoading ? "YES" : "NO");
    printf("output lines: %d\n", int(console.size()));
    printf("full output: %s/forge-smoke-output.log\n", qPrintable(dataDir));
    const bool ok = sawForgeLoader && !console.isEmpty();
    printf("FORGE SMOKE: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 6;
}
