// tests/launch/LaunchTest.cpp — command-line building against real version JSONs,
// auth args for offline accounts, natives extraction, quick play JSON.
#include <QtTest/QtTest>

#include "accounts/Account.h"
#include "core/FileSystem.h"
#include "core/Json.h"
#include "core/Paths.h"
#include "launch/CommandBuilder.h"
#include "launch/LaunchTask.h"
#include "minecraft/VersionFile.h"

#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::Launch;
using namespace OpenBlock::Minecraft;

class LaunchTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    QString fixture(const QString& id) const {
        QFile f(QStringLiteral(OPENBLOCK_FIXTURES_DIR) + QStringLiteral("/versionjson/") + id +
                QStringLiteral(".json"));
        if (!f.open(QIODevice::ReadOnly)) return {};
        return QString::fromUtf8(f.readAll());
    }

    LaunchPlaceholders makePlaceholders(const QTemporaryDir& tmp) const {
        LaunchPlaceholders ph;
        ph.authPlayerName = QStringLiteral("Steve_Test");
        ph.authUuid = QStringLiteral("5627dd98-e6be-3c21-b8a8-e92344183641");
        ph.authAccessToken = QStringLiteral("0");
        ph.userType = QStringLiteral("legacy");
        ph.versionName = QStringLiteral("1.20.4");
        ph.assetsIndexName = QStringLiteral("17");
        ph.gameDirectory = tmp.filePath("minecraft");
        ph.assetsDirectory = Paths::assetVirtualDir() + QStringLiteral("/17");
        ph.clientJarOverride = tmp.filePath("client.jar");
        return ph;
    }

   private slots:
    void initTestCase() {
        Paths::initialize(m_dir.path());
        // Fake a client jar so the classpath includes it.
        QVERIFY(FS::atomicWrite(m_dir.filePath("client.jar"), QByteArray("fake-jar")));
    }

    void build1204Command() {
        const auto base = VersionFile::parse(fixture("1.20.4").toUtf8());
        QVERIFY(base.has_value());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {});
        QCOMPARE(profile.javaMajor, 17);
        QVERIFY(!profile.gameArgs.isEmpty());
        QVERIFY(!profile.jvmArgs.isEmpty());

        JvmOptions opts;
        opts.javaPath = QStringLiteral("/usr/bin/java");
        opts.minMemoryMiB = 512;
        opts.maxMemoryMiB = 2048;
        LaunchPlaceholders ph = makePlaceholders(m_dir);

        const QString nativesDir = m_dir.filePath("natives");
        const BuildResult r =
            CommandBuilder::build(profile, opts, ph, nativesDir, Paths::librariesDir(), {});
        QVERIFY2(r.ok(), qPrintable(r.error));

        const QStringList cmd = r.commandLine;
        // Starts with java.
        QCOMPARE(cmd.first(), QStringLiteral("/usr/bin/java"));
        // Memory flags.
        QVERIFY(cmd.contains(QStringLiteral("-Xms512M")));
        QVERIFY(cmd.contains(QStringLiteral("-Xmx2048M")));
        // Library path before classpath.
        QVERIFY(cmd.contains(QStringLiteral("-Djava.library.path=%1").arg(nativesDir)));
        // Classpath flag with the client jar first.
        const int cpIdx = cmd.indexOf(QStringLiteral("-cp"));
        QVERIFY(cpIdx > 0);
        const QStringList cpEntries = cmd.at(cpIdx + 1).split(u':');
        QCOMPARE(cpEntries.first(), ph.clientJarOverride);
        QVERIFY(cpEntries.size() > 10);  // vanilla 1.20.4 has many libraries
        // Main class.
        QVERIFY(cmd.contains(QStringLiteral("net.minecraft.client.main.Main")));
        // Game args include auth (offline session).
        QVERIFY(cmd.contains(QStringLiteral("--username")));
        const int uIdx = cmd.indexOf(QStringLiteral("--username"));
        QCOMPARE(cmd.at(uIdx + 1), QStringLiteral("Steve_Test"));
        QVERIFY(cmd.contains(QStringLiteral("--uuid")));
        QVERIFY(cmd.contains(QStringLiteral("--accessToken")));
        QVERIFY(cmd.contains(QStringLiteral("--userType")));
        const int tIdx = cmd.indexOf(QStringLiteral("--userType"));
        QCOMPARE(cmd.at(tIdx + 1), QStringLiteral("legacy"));
        // Assets args.
        QVERIFY(cmd.contains(QStringLiteral("--assetsDir")));
        QVERIFY(cmd.contains(QStringLiteral("--assetIndex")));
        // No duplicate -cp.
        QCOMPARE(cmd.count(QStringLiteral("-cp")), 1);
        // No unresolved placeholders anywhere.
        for (const QString& a : cmd) {
            QVERIFY2(!a.contains(QStringLiteral("${")), qPrintable(a));
        }
    }

    void build1710LegacyArgs() {
        const auto base = VersionFile::parse(fixture("1.7.10").toUtf8());
        QVERIFY(base.has_value());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {});
        // Legacy: minecraftArguments string used; javaMajor 8.
        QCOMPARE(profile.javaMajor, 8);
        QVERIFY(profile.minecraftArguments.contains(QStringLiteral("--username")));

        JvmOptions opts;
        opts.javaPath = QStringLiteral("/usr/bin/java");
        LaunchPlaceholders ph = makePlaceholders(m_dir);
        ph.versionName = QStringLiteral("1.7.10");
        ph.assetsIndexName = QStringLiteral("1.7.4");

        const BuildResult r =
            CommandBuilder::build(profile, opts, ph, m_dir.filePath("natives"),
                                  Paths::librariesDir(), {});
        QVERIFY2(r.ok(), qPrintable(r.error));
        const QStringList cmd = r.commandLine;
        // Legacy main class.
        QVERIFY(cmd.contains(QStringLiteral("net.minecraft.client.main.Main")));
        // Auth args present via the legacy string substitution.
        const int uIdx = cmd.indexOf(QStringLiteral("--username"));
        QVERIFY(uIdx > 0);
        QCOMPARE(cmd.at(uIdx + 1), QStringLiteral("Steve_Test"));
        // --assetIndex with the legacy assets id.
        const int aiIdx = cmd.indexOf(QStringLiteral("--assetIndex"));
        QVERIFY(aiIdx > 0);
        QCOMPARE(cmd.at(aiIdx + 1), QStringLiteral("1.7.4"));
    }

    void demoModeFlag() {
        const auto base = VersionFile::parse(fixture("1.20.4").toUtf8());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {});
        JvmOptions opts;
        opts.javaPath = QStringLiteral("/usr/bin/java");
        LaunchPlaceholders ph = makePlaceholders(m_dir);
        ph.demoMode = true;
        const BuildResult r =
            CommandBuilder::build(profile, opts, ph, m_dir.filePath("natives"),
                                  Paths::librariesDir(), {});
        QVERIFY(r.ok());
        QVERIFY(r.commandLine.contains(QStringLiteral("--demo")));
        // Non-demo build must NOT include --demo.
        ph.demoMode = false;
        const BuildResult r2 =
            CommandBuilder::build(profile, opts, ph, m_dir.filePath("natives"),
                                  Paths::librariesDir(), {});
        QVERIFY(!r2.commandLine.contains(QStringLiteral("--demo")));
    }

    void quickPlayJson() {
        LaunchPlaceholders ph = makePlaceholders(m_dir);
        QVERIFY(CommandBuilder::quickPlayJson(ph).isEmpty());  // disabled
        ph.quickPlayServer = QStringLiteral("mc.example.com");
        ph.quickPlayPort = QStringLiteral("25565");
        const QJsonObject obj = Json::parseObject(CommandBuilder::quickPlayJson(ph));
        QCOMPARE(obj.value(u"multiplayer").toObject().value(u"server").toString(),
                 QStringLiteral("mc.example.com"));
        QCOMPARE(obj.value(u"multiplayer").toObject().value(u"port").toInt(), 25565);
    }

    void quickPlaySingleplayerArgs() {
        const auto base = VersionFile::parse(fixture("1.20.6").toUtf8());
        QVERIFY(base.has_value());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {});
        JvmOptions opts;
        opts.javaPath = QStringLiteral("/usr/bin/java");
        LaunchPlaceholders ph = makePlaceholders(m_dir);
        ph.quickPlayWorld = QStringLiteral("My World");
        const BuildResult r =
            CommandBuilder::build(profile, opts, ph, m_dir.filePath("natives"),
                                  Paths::librariesDir(), {});
        QVERIFY(r.ok());
        QVERIFY(r.commandLine.contains(QStringLiteral("--quickPlaySingleplayer")));
        const int idx = r.commandLine.indexOf(QStringLiteral("--quickPlaySingleplayer"));
        QCOMPARE(r.commandLine.at(idx + 1), QStringLiteral("My World"));
    }

    void nativesExtraction() {
        // Build a synthetic natives jar with META-INF/ and a real .so entry.
        const QString staging = m_dir.filePath("native-src");
        QVERIFY(FS::ensureDirectoryExists(staging));
        QVERIFY(FS::atomicWrite(staging + "/META-INF/MANIFEST.MF", "Manifest-Version: 1.0"));
        QVERIFY(FS::atomicWrite(staging + "/libtest.so", QByteArray("\x7fELF-fake-natives", 16)));
        QVERIFY(FS::atomicWrite(staging + "/README.txt", "extracted too"));
        const QString jar = Paths::librariesDir() + QStringLiteral("/org/test/test-natives/1.0/test-natives-1.0-natives-linux.jar");
        QVERIFY(FS::ensureFilePathExists(jar));
        QVERIFY(FS::createZipFromDir(staging, jar, nullptr, {}));

        // Minimal synthetic profile (no real libraries — avoids needing downloads).
        const auto base = VersionFile::parse(QByteArray("{\"id\":\"native-test\",\"mainClass\":\"x\"}"));
        QVERIFY(base.has_value());
        ResolvedProfile profile = MinecraftProfile::resolve(*base, {});

        // Add our synthetic natives library.
        Library lib;
        lib.name = "org.test:test-natives:1.0";
        lib.coords = MavenKoordinate::fromString("org.test:test-natives:1.0");
        lib.natives.insert(QStringLiteral("linux"), QStringLiteral("natives-linux"));
        DownloadInfo di;
        di.url = jar;
        lib.classifiers.insert(QStringLiteral("natives-linux"), di);
        profile.libraries.push_back(lib);

        const QString nativesDir = m_dir.filePath("natives-test");
        QString err;
        const int extracted =
            extractNativesForProfile(profile, Paths::librariesDir(), nativesDir,
                                     QStringLiteral("linux"), &err);
        QVERIFY2(extracted >= 2, qPrintable(err));
        QVERIFY(FS::isFile(nativesDir + QStringLiteral("/libtest.so")));
        QVERIFY(FS::isFile(nativesDir + QStringLiteral("/README.txt")));
        QVERIFY(!FS::isFile(nativesDir + QStringLiteral("/META-INF/MANIFEST.MF")));  // excluded
        // Cleaning per launch: extract again into the same dir → same result.
        const int again = extractNativesForProfile(profile, Paths::librariesDir(), nativesDir,
                                                   QStringLiteral("linux"), &err);
        QCOMPARE(again, extracted);
    }

    void missingFilesDetection() {
        const auto base = VersionFile::parse(fixture("1.20.4").toUtf8());
        QVERIFY(base.has_value());
        const ResolvedProfile profile = MinecraftProfile::resolve(*base, {});
        DownloadContext ctx;
        ctx.librariesDir = Paths::librariesDir();
        ctx.objectsDir = Paths::assetObjectsDir();
        ctx.indexesDir = Paths::assetIndexesDir();
        ctx.clientJarPath = m_dir.filePath("client.jar");
        ctx.metaCacheDir = Paths::metaCacheDir();
        ctx.rules = RuleContext::current();
        // Empty store → client jar + libraries + asset index missing.
        const QList<GameDownloader::MissingFile> missing = GameDownloader::missingFiles(profile, ctx);
        QVERIFY(missing.size() > 10);
        bool hasClient = false, hasIndex = false;
        for (const auto& f : missing) {
            if (f.destPath == ctx.clientJarPath) hasClient = true;
            if (f.destPath.endsWith(QStringLiteral(".json")) &&
                f.destPath.contains(Paths::assetIndexesDir()))
                hasIndex = true;
            QVERIFY(f.url.startsWith(QStringLiteral("https://")));
        }
        QVERIFY(hasClient);
        QVERIFY(hasIndex);
    }

    void diskSpaceCheck() {
        QString msg;
        QVERIFY(GameDownloader::checkDiskSpace(m_dir.path(), 1024, &msg));
        QVERIFY(msg.isEmpty());
        // Absurd requirement fails with a message.
        QVERIFY(!GameDownloader::checkDiskSpace(m_dir.path(), qint64(1) << 50, &msg));
        QVERIFY(!msg.isEmpty());
    }
};

QTEST_MAIN(LaunchTest)
#include "LaunchTest.moc"
