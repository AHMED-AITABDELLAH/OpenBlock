// tests/modplatform/LoaderTest.cpp — loader metadata (real Fabric meta fetch) and
// the Forge processor runner against a synthetic installer profile.
#include <QtTest/QtTest>

#include "core/FileSystem.h"
#include "core/Paths.h"
#include "minecraft/Profile.h"
#include "minecraft/VersionFile.h"
#include "modplatform/ForgeInstaller.h"
#include "modplatform/LoaderMeta.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::ModPlatform;
using namespace OpenBlock::Minecraft;

class LoaderTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void fabricProfileFetch() {
        // Real network fetch: Fabric meta profile for 1.20.4 + latest loader.
        const QList<LoaderVersion> loaders = LoaderMeta::fabricVersions();
        if (loaders.isEmpty()) {
            QSKIP("fabric meta unreachable");
        }
        QVERIFY(!loaders.first().version.isEmpty());
        QString err;
        QByteArray patch;
        QVERIFY2(LoaderMeta::fabricPatch(QStringLiteral("1.20.4"), loaders.first().version,
                                         &patch, &err),
                 qPrintable(err));
        // The profile is a version JSON with inheritsFrom and KnotClient main.
        const auto vf = VersionFile::parse(patch, &err);
        QVERIFY2(vf.has_value(), qPrintable(err));
        QCOMPARE(vf->inheritsFrom, QStringLiteral("1.20.4"));
        QVERIFY(vf->mainClass.startsWith(QStringLiteral("net.fabricmc.loader")));
        QVERIFY(!vf->libraries.isEmpty());
        // Composition onto a minimal base resolves to the loader main class with
        // fabric libraries merged.
        VersionFile base;
        base.id = QStringLiteral("1.20.4");
        base.mainClass = QStringLiteral("net.minecraft.client.main.Main");
        const ResolvedProfile profile = MinecraftProfile::resolve(base, {*vf});
        QCOMPARE(profile.mainClass, vf->mainClass);
        bool hasFabricLib = false;
        for (const Library& l : profile.libraries)
            if (l.name.contains(QStringLiteral("fabric-loader"))) hasFabricLib = true;
        QVERIFY(hasFabricLib);
    }

    void quiltProfileFetch() {
        const QList<LoaderVersion> loaders = LoaderMeta::quiltVersions();
        if (loaders.isEmpty()) {
            QSKIP("quilt meta unreachable");
        }
        QString err;
        QByteArray patch;
        QVERIFY2(LoaderMeta::quiltPatch(QStringLiteral("1.20.4"), loaders.first().version,
                                        &patch, &err),
                 qPrintable(err));
        const auto vf = VersionFile::parse(patch, &err);
        QVERIFY2(vf.has_value(), qPrintable(err));
        QVERIFY(!vf->libraries.isEmpty());
    }

    void forgeInstallerUrl() {
        const QString url = LoaderMeta::forgeInstallerUrl(
            QStringLiteral("1.20.4"), QStringLiteral("1.20.4-forge-49.0.30"));
        QCOMPARE(url,
                 QStringLiteral("https://maven.minecraftforge.net/net/minecraftforge/forge/"
                                "1.20.4-49.0.30/forge-1.20.4-49.0.30-installer.jar"));
        const QString neo = LoaderMeta::neoForgeInstallerUrl(
            QStringLiteral("1.20.4"), QStringLiteral("20.4.237"));
        QVERIFY(neo.contains(QStringLiteral("net/neoforged/neoforge/20.4.237/")));
    }

    void forgeProcessorRunner() {
        // Synthetic install profile with one trivial processor (jar utility).
        // Uses the JDK's jar tool? Processors run java -cp <libs> <main>; use a tiny
        // Java program compiled at runtime? Instead: main = "com.sun.jdi..." is not
        // available — run a REAL trivial processor: sun.security? Simplest reliable:
        // use `jdk.jshell`? Not a main-class. Use `com.sun.tools.javac`? Not in JRE.
        // The sandbox has a full JDK 21 (openjdk-21-jre-headless includes jdk.jshell).
        // Use "jdk.jshell.execution.LocalEnv"? Too fragile.
        // Instead run the processor JVM with main=java class "sun.launcher.LauncherHelper"
        // no. Pragmatic: verify runProcessors() fails cleanly on a bogus processor
        // and succeeds on the JDK's built-in 'jdk.jcmd' is not a class...
        // The honest synthetic test: main = "java.lang.ProcessBuilder\$PdLoader"? no.
        // Use the JDK tool provider: 'com.sun.tools.jdi' not guaranteed.
        // → Use a tiny Java source compiled with javac if available.
        const QString javaPath = QStringLiteral("/usr/bin/java");
        if (!QFileInfo::exists(javaPath)) {
            QSKIP("no java");
        }
        // Find javac next to java (/usr/lib/jvm/java-21-openjdk-amd64/bin/javac).
        QDir javaDir(QFileInfo(javaPath).absolutePath());
        const QString javac = javaDir.filePath(QStringLiteral("javac"));
        if (!QFileInfo::exists(javac)) {
            QSKIP("no javac (JRE only)");
        }

        // Build a trivial "processor" class that writes a file with a fixed string.
        const QString work = m_dir.filePath("forge-test");
        QVERIFY(FS::ensureDirectoryExists(work));
        const QString srcFile = work + QStringLiteral("/HelloProcessor.java");
        QVERIFY(FS::atomicWrite(
            srcFile,
            "import java.nio.file.*;\n"
            "public class HelloProcessor {\n"
            "  public static void main(String[] a) throws Exception {\n"
            "    Files.write(Paths.get(a[0]), \"processed\".getBytes());\n"
            "  }\n"
            "}\n"));
        QProcess pc;
        pc.start(javac, {srcFile, QStringLiteral("-d"), work});
        QVERIFY(pc.waitForFinished(30000));
        QCOMPARE(pc.exitCode(), 0);

        // Profile: classpath = work dir; args = output path; output verified by sha1.
        const QString outFile = work + QStringLiteral("/out.txt");
        QJsonObject profile;
        profile.insert(u"processors",
                       QJsonArray{QJsonObject{
                           {QStringLiteral("main"), QStringLiteral("HelloProcessor")},
                           {QStringLiteral("classpath"), QJsonArray{work}},
                           {QStringLiteral("args"), QJsonArray{outFile}},
                           {QStringLiteral("outputs"),
                            QJsonObject{{outFile, QStringLiteral("")}}}}});
        ForgeInstaller::Options options;
        options.javaPath = javaPath;
        options.librariesDir = Paths::librariesDir();
        options.clientJarPath = work;
        options.cacheDir = work;

        QString err;
        double lastProgress = 0;
        const ForgeInstaller::Result result = ForgeInstaller::runProcessors(
            profile, options, &err,
            [&](const QString&, double p) { lastProgress = p; });
        QVERIFY2(result == ForgeInstaller::Result::Success, qPrintable(err));
        QCOMPARE(FS::readTextFile(outFile), QStringLiteral("processed"));
        QCOMPARE(lastProgress, 1.0);

        // Failure case: bogus main class → ProcessorFailed with message.
        QJsonObject badProfile;
        badProfile.insert(u"processors",
                          QJsonArray{QJsonObject{{QStringLiteral("main"),
                                                  QStringLiteral("does.not.Exist")}}});
        QString err2;
        const ForgeInstaller::Result bad = ForgeInstaller::runProcessors(
            badProfile, options, &err2, nullptr);
        QCOMPARE(bad, ForgeInstaller::Result::ProcessorFailed);
        QVERIFY(!err2.isEmpty());
    }

    void substitution() {
        ForgeInstaller::Options options;
        options.clientJarPath = QStringLiteral("/mc/client.jar");
        options.cacheDir = QStringLiteral("/root");
        options.librariesDir = QStringLiteral("/libs");
        QJsonObject dataMap;
        dataMap.insert(QStringLiteral("BINPATCH"), QStringLiteral("/binpatch/client.lzma"));
        const QString out = ForgeInstaller::substituteData(
            QStringLiteral("{BINPATCH}:{MINECRAFT_JAR}:{LIBRARY_DIR}:{SIDE}"), QJsonObject(),
            options, dataMap);
        QCOMPARE(out, QStringLiteral("/binpatch/client.lzma:/mc/client.jar:/libs:client"));
    }
};

QTEST_MAIN(LoaderTest)
#include "LoaderTest.moc"
