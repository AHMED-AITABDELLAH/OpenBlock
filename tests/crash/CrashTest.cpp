// tests/crash/CrashTest.cpp — crash analyzer: OOM, missing Fabric dependency,
// wrong Java, GL failure; headline extraction.
#include <QtTest/QtTest>

#include "core/FileSystem.h"
#include "core/Paths.h"
#include "crash/CrashAnalyzer.h"

#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::Crash;

class CrashTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    QString writeCrash(const QString& body) const {
        const QString p =
            m_dir.filePath(QStringLiteral("crash-%1.txt").arg(qHash(body)));
        FS::atomicWrite(p, body.toUtf8());
        return p;
    }

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void outOfMemoryHeap() {
        const QString path = writeCrash(QStringLiteral(
            "---- Minecraft Crash Report ----\n"
            "Description: Exception in server tick loop\n\n"
            "java.lang.OutOfMemoryError: Java heap space\n"
            "\tat java.util.Arrays.copyOf(Arrays.java:3236)\n"));
        const Finding f = CrashAnalyzer::analyzeFile(path);
        QCOMPARE(f.cause, Cause::OutOfMemoryHeap);
        QVERIFY(f.title.contains(QStringLiteral("out of memory"), Qt::CaseInsensitive));
        QVERIFY(!f.suggestions.isEmpty());
        QVERIFY(f.suggestions.first().contains(QStringLiteral("memory")));
        // Acceptance #11: analyzer flags the OOM cause from console text too.
        const Finding f2 = CrashAnalyzer::analyzeText(
            QStringLiteral("java.lang.OutOfMemoryError: Java heap space\n"));
        QCOMPARE(f2.cause, Cause::OutOfMemoryHeap);
    }

    void missingFabricDependency() {
        // Real Fabric mod-resolution failure text (acceptance #11).
        const QString text = QStringLiteral(
            "net.fabricmc.loader.impl.discovery.ModResolutionException: Could not "
            "resolve valid mod configuration\n"
            "\t- Mod 'create-1.20.4' requires 'fabric-api' but it is missing!\n");
        const Finding f = CrashAnalyzer::analyzeText(text);
        QCOMPARE(f.cause, Cause::MissingDependency);
        QVERIFY(f.title.contains(QStringLiteral("dependency"), Qt::CaseInsensitive));
        QVERIFY(!f.suggestions.isEmpty());
    }

    void wrongJavaVersion() {
        const Finding f = CrashAnalyzer::analyzeText(QStringLiteral(
            "java.lang.UnsupportedClassVersionError: net/minecraft/client/main/Main "
            "has been compiled by a more recent version of the Java Runtime "
            "(class file version 61.0)"));
        QCOMPARE(f.cause, Cause::WrongJavaVersion);
    }

    void graphicsFailure() {
        const Finding f = CrashAnalyzer::analyzeText(QStringLiteral(
            "[main/ERROR]: GLFW error 65543: GLX: Failed to create context"));
        QCOMPARE(f.cause, Cause::GraphicsDriver);
    }

    void optifineConflict() {
        const Finding f = CrashAnalyzer::analyzeText(QStringLiteral(
            "Fabric loader detected OptiFine in the mod folder; OptiFine + Fabric "
            "is not a supported combination"));
        QCOMPARE(f.cause, Cause::ModConflictOptiFine);
    }

    void diskFull() {
        const Finding f = CrashAnalyzer::analyzeText(QStringLiteral(
            "java.io.IOException: No space left on device"));
        QCOMPARE(f.cause, Cause::DiskFull);
    }

    void cleanLogNoFinding() {
        const Finding f = CrashAnalyzer::analyzeText(QStringLiteral(
            "[Render thread/INFO]: Setting user: Steve_Test\n"
            "[Render thread/INFO]: Backend library: LWJGL version 3.3.2\n"));
        QCOMPARE(f.cause, Cause::None);
    }

    void headlineExtraction() {
        const QString text = QStringLiteral(
            "---- Minecraft Crash Report ----\n"
            "// I bet you can't find me\n\n"
            "Description: Initializing game\n\n"
            "java.lang.IllegalStateException: GLFW window failed\n");
        QCOMPARE(CrashAnalyzer::crashReportHeadline(text),
                 QStringLiteral("Initializing game"));
    }

    void missingFileEmpty() {
        const Finding f = CrashAnalyzer::analyzeFile(QStringLiteral("/nonexistent/crash.txt"));
        QCOMPARE(f.cause, Cause::None);
    }
};

QTEST_MAIN(CrashTest)
#include "CrashTest.moc"
