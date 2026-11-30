// scripts/offline-launch-smoke.cpp — end-to-end acceptance run:
// fresh data dir -> download 1.20.4 fully (real Mojang endpoints) -> offline
// account "Steve_Test" -> launch with the real JVM -> verify the game reaches
// the loading stage (log lines), then kill it. Headless-safe: the game is
// expected to die at GL init; loading-stage logs are the success signal.
#include <QApplication>
#include <QEventLoop>
#include <QFile>
#include <QTimer>

#include "accounts/Account.h"
#include "core/Logging.h"
#include "minecraft/InstanceList.h"
#include "core/FileSystem.h"
#include "core/Paths.h"
#include "launch/LaunchTask.h"
#include "minecraft/GameDownloader.h"
#include "minecraft/Instance.h"
#include "minecraft/Manifest.h"
#include "minecraft/VersionFile.h"
#include "net/Net.h"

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

    const QString dataDir = QStringLiteral("/tmp/ob-launch-smoke");
    FS::removeDirectoryRecursive(dataDir);
    Paths::initialize(dataDir);
    LogStore::instance().setLogFile(Paths::logFile());

    // 1. Prime the version JSON (from the committed fixtures = what a previous
    //    manifest fetch would have cached).
    const QString fixtureDir =
        QStringLiteral(OPENBLOCK_FIXTURES_DIR) + QStringLiteral("/versionjson");
    if (!FS::ensureDirectoryExists(Paths::metaCacheDir() + QStringLiteral("/versions"))) return 3;
    QFile::copy(fixtureDir + QStringLiteral("/1.20.4.json"),
                Paths::metaCacheDir() + QStringLiteral("/versions/1.20.4.json"));
    // Manifest cache too (offline-safe listing).
    QFile::copy(fixtureDir + QStringLiteral("/manifest_v2.json"),
                Paths::metaCacheDir() + QStringLiteral("/version_manifest_v2.json"));

    // 2. Create the instance.
    Minecraft::SetAppSettings(nullptr);
    QString err;
    Minecraft::InstanceList list;
    Minecraft::Instance* inst =
        list.create(QStringLiteral("1.20.4-smoke"), QStringLiteral("1.20.4"),
                    QStringLiteral("1.20.4 Smoke Test"), &err);
    if (!inst) {
        fprintf(stderr, "instance create failed: %s\n", qPrintable(err));
        return 3;
    }

    // 3. Download everything for 1.20.4 (real network).
    QStringList warnings;
    QString perr;
    const auto profile = inst->resolveProfile(&warnings, &perr);
    if (!profile.has_value()) {
        fprintf(stderr, "resolve failed: %s\n", qPrintable(perr));
        return 3;
    }
    Minecraft::DownloadContext ctx;
    ctx.librariesDir = Paths::librariesDir();
    ctx.objectsDir = Paths::assetObjectsDir();
    ctx.indexesDir = Paths::assetIndexesDir();
    ctx.clientJarPath = inst->clientJarPath();
    ctx.metaCacheDir = Paths::metaCacheDir();
    ctx.rules = Minecraft::RuleContext::current();
    printf("[smoke] downloading 1.20.4 (client+libs+assets)...\n");
    const int dl = runTaskBlocking(Minecraft::GameDownloader::task(*profile, ctx, nullptr, 12).get());
    if (dl != 0) return 4;
    Minecraft::GameDownloader::finalizeAssets(*profile, ctx, &err);
    const QList<Minecraft::GameDownloader::MissingFile> missing =
        Minecraft::GameDownloader::missingFiles(*profile, ctx);
    printf("[smoke] download done, missing files after: %d\n", int(missing.size()));
    if (!missing.isEmpty()) return 5;

    // 4. Offline account.
    const Accounts::Account account = Accounts::Account::offline(QStringLiteral("Steve_Test"), &err);
    if (!account.isValid()) {
        fprintf(stderr, "account failed: %s\n", qPrintable(err));
        return 3;
    }
    printf("[smoke] offline account: %s uuid=%s\n", qPrintable(account.name),
           qPrintable(account.uuid));

    // 5. Launch (real JVM; headless — expect GL failure after the loading stage).
    Launch::LaunchTask::Options options;
    options.session.username = account.name;
    options.session.uuid = account.uuid;
    options.session.accessToken = account.accessToken;
    options.session.userType = account.userType;
    options.session.valid = true;
    options.offlineMode = false;

    auto* launch = new Launch::LaunchTask(*inst, options, nullptr);
    QStringList console;
    QString exitNote;
    bool sawLwjgl = false, sawLoading = false, sawCommandLine = false;
    bool running = false;
    QObject::connect(launch, &Launch::LaunchTask::gameOutput,
                     [&](const QString& line) {
                         console << line;
                         if (line.contains(QStringLiteral("LWJGL"))) sawLwjgl = true;
                         if (line.contains(QStringLiteral("Loading for game")) ||
                             line.contains(QStringLiteral("Loading Minecraft")))
                             sawLoading = true;
                         if (line.contains(QStringLiteral("[launch] game started"))) {
                             sawCommandLine = true;
                             running = true;
                         }
                         fprintf(stderr, "[game] %s\n", qPrintable(line));
                     });
    QObject::connect(launch, &Launch::LaunchTask::gameExited,
                     [&](int code, QProcess::ExitStatus st) {
                         exitNote = QStringLiteral("exit code %1 (%2)")
                                        .arg(code)
                                        .arg(st == QProcess::CrashExit ? "crash" : "normal");
                     });

    printf("[smoke] launching...\n");
    QEventLoop loop;
    QObject::connect(launch, &Task::finished, [&](bool) { loop.quit(); });
    QTimer::singleShot(180000, &loop, &QEventLoop::quit);  // hard cap 3 min
    launch->start();
    // Give the game up to 45 s to produce loading logs, then kill.
    QTimer killTimer;
    killTimer.setSingleShot(true);
    QObject::connect(&killTimer, &QTimer::timeout, launch, &Launch::LaunchTask::killGame);
    killTimer.start(45000);
    loop.exec();

    // 6. Report.
    printf("\n===== SMOKE RESULT =====\n");
    printf("command line built: %s\n", sawCommandLine ? "YES" : "NO");
    printf("game process started: %s\n", running ? "YES" : "NO");
    printf("loading logs seen: %s (loading=%d lwjgl=%d)\n", exitNote.toUtf8().constData(),
           int(sawLoading), int(sawLwjgl));
    printf("output lines: %d\n", int(console.size()));
    const QString outPath = dataDir + QStringLiteral("/smoke-output.log");
    FS::atomicWrite(outPath, console.join(u'\n').toUtf8());
    printf("full output: %s\n", qPrintable(outPath));

    const bool ok = sawCommandLine && running && (sawLoading || sawLwjgl) && !console.isEmpty();
    printf("SMOKE: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 6;
}
