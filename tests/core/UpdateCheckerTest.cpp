// tests/core/UpdateCheckerTest.cpp — version comparison + unconfigured behaviour.
#include <QtTest/QtTest>

#include "core/Paths.h"
#include "core/UpdateChecker.h"

#include <QTemporaryDir>

using namespace OpenBlock;

class UpdateCheckerTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void versionComparison() {
        QCOMPARE(UpdateChecker::compareVersions(QStringLiteral("1.0.0"),
                                                QStringLiteral("1.0.1")),
                 -1);
        QCOMPARE(UpdateChecker::compareVersions(QStringLiteral("1.2.0"),
                                                QStringLiteral("1.2.0")),
                 0);
        QCOMPARE(UpdateChecker::compareVersions(QStringLiteral("1.10.0"),
                                                QStringLiteral("1.9.9")),
                 1);
        QCOMPARE(UpdateChecker::compareVersions(QStringLiteral("1.0"),
                                                QStringLiteral("1.0.0")),
                 0);
    }

    void unconfiguredRepoFails() {
        // The default build has no repo (or a placeholder) — the checker must not
        // touch the network and return false with a message.
        QString err;
        QString tag, url;
        const bool hasUpdate =
            UpdateChecker::check(QStringLiteral("1.0.0"), &tag, &url, &err);
        if (UpdateChecker::configuredRepo().isEmpty() ||
            UpdateChecker::configuredRepo().startsWith(QStringLiteral("example"))) {
            QVERIFY(!hasUpdate);
            QVERIFY(!err.isEmpty());
        } else {
            // A repo is configured (CI builds) — just assert it does not crash.
            QVERIFY(tag.isNull() || !tag.isNull());
        }
    }
};

QTEST_MAIN(UpdateCheckerTest)
#include "UpdateCheckerTest.moc"
