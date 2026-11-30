// tests/java/JavaTest.cpp — compat rules, adoptium URL, real Java checker.
#include <QtTest/QtTest>

#include "core/Paths.h"
#include "java/Java.h"

#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::Java;

class JavaTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void requiredMajorPerMcVersion() {
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.7.10")), 8);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.12.2")), 8);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.16.5")), 8);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.17.1")), 16);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.18.2")), 17);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.20.4")), 17);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.20.5")), 21);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.20.6")), 21);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("1.21.1")), 21);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("b1.7.3")), 8);
        QCOMPARE(JavaCompat::requiredMajor(QStringLiteral("garbage")), 8);
    }

    void verdicts() {
        JavaInstall j8;
        j8.major = 8;
        j8.path = "/usr/bin/java";
        JavaInstall j17;
        j17.major = 17;
        j17.path = "/usr/bin/java17";
        JavaInstall j99;
        j99.major = 99;
        j99.path = "/usr/bin/java99";
        QCOMPARE(JavaCompat::verdict(j8, 8), JavaCompat::Verdict::Ok);
        QCOMPARE(JavaCompat::verdict(j8, 17), JavaCompat::Verdict::TooOld);
        QCOMPARE(JavaCompat::verdict(j17, 17), JavaCompat::Verdict::Ok);
        QCOMPARE(JavaCompat::verdict(j99, 17), JavaCompat::Verdict::TooNew);
        JavaInstall invalid;
        QCOMPARE(JavaCompat::verdict(invalid, 8), JavaCompat::Verdict::Unknown);
    }

    void memorySuggestion() {
        // 8 GiB system → 1 GiB (8192/8); 32 GiB → capped 8192; 2 GiB → floor 1024.
        QCOMPARE(JavaCompat::suggestedMemoryMiB(8LL * 1024 * 1024 * 1024), 1024);
        QCOMPARE(JavaCompat::suggestedMemoryMiB(64LL * 1024 * 1024 * 1024), 8192);
        QCOMPARE(JavaCompat::suggestedMemoryMiB(2LL * 1024 * 1024 * 1024), 1024);
    }

    void adoptiumUrlShape() {
        const QString url = RuntimeManager::adoptiumUrl(21, QStringLiteral("linux"),
                                                        QStringLiteral("x64"));
        QVERIFY(url.startsWith(QStringLiteral("https://api.adoptium.net/v3/binary/latest/21/ga/")));
        QVERIFY(url.contains(QStringLiteral("linux/x64/jre/hotspot")));
    }

    void runtimeInfoNotInstalled() {
        const auto info = RuntimeManager::runtimeInfo(99);
        QVERIFY(!info.installed);
        QVERIFY(info.javaPath.isEmpty());
    }

    void realJavaChecker() {
        // The sandbox has Java 21 on PATH.
        const QString javaPath = QStringLiteral("/usr/bin/java");
        if (!QFileInfo::exists(javaPath)) {
            QSKIP("no system java");
        }
        const JavaChecker::Result r = JavaChecker::check(javaPath);
        QVERIFY2(r.ok, qPrintable(r.errorText));
        QVERIFY(r.install.major >= 17);
        QVERIFY(r.install.is64Bit);
        QVERIFY(QFileInfo(r.install.path).isAbsolute());
    }

    void brokenJavaPathFails() {
        const JavaChecker::Result r = JavaChecker::check(QStringLiteral("/nonexistent/java"));
        QVERIFY(!r.ok);
        QVERIFY(!r.errorText.isEmpty());
    }

    void discoveryScansEnvironment() {
        // PATH contains /usr/bin with java — discovery must find at least one.
        const QList<JavaInstall> found = JavaDiscovery::scanEnvironment();
        QVERIFY(!found.isEmpty());
    }
};

QTEST_MAIN(JavaTest)
#include "JavaTest.moc"
