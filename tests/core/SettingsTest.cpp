// tests/core/SettingsTest.cpp — schema migrations, child overrides, persistence.
#include <QtTest/QtTest>

#include "core/Settings.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include "core/FileSystem.h"
#include "core/Json.h"
#include "AppConfig.h"

using namespace OpenBlock;

class SettingsTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

   private slots:
    void freshStoreDefaults() {
        Settings s(m_dir.filePath("settings.json"));
        QVERIFY(s.load());
        QCOMPARE(s.schemaVersion(), OpenBlock::SettingsSchemaVersion);
        QCOMPARE(s.getBool("nonexistent", true), true);
        QCOMPARE(s.getInt("nonexistent", 7), 7);
    }

    void typedRoundtrip() {
        const QString f = m_dir.filePath("typed.json");
        Settings s(f);
        s.set("flag", true);
        s.set("count", 42);
        s.set("name", "hello");
        s.set("ratio", 1.25);
        s.set("list", QStringList{"a", "b"});
        QVERIFY(s.save());
        QVERIFY(FS::isFile(f));

        Settings s2(f);
        QVERIFY(s2.load());
        QCOMPARE(s2.getBool("flag"), true);
        QCOMPARE(s2.getInt("count"), 42);
        QCOMPARE(s2.getString("name"), QStringLiteral("hello"));
        QCOMPARE(s2.getDouble("ratio"), 1.25);
        QCOMPARE(s2.getStringList("list"), (QStringList{"a", "b"}));
        // Human-readable JSON with schema version.
        const QJsonObject obj = Json::parseObject(FS::readBinaryFile(f));
        QVERIFY(obj.contains("schemaVersion"));
        QVERIFY(obj.contains("name"));
    }

    void migration0to1() {
        // A v0 file with a "memory" object must migrate into flat keys.
        const QString f = m_dir.filePath("old0.json");
        QJsonObject mem{{"min", 512}, {"max", 4096}};
        QJsonObject old{{"memory", mem}};
        old.insert("schemaVersion", 0);
        QVERIFY(FS::atomicWrite(f, QJsonDocument(old).toJson()));

        Settings s(f);
        QVERIFY(s.load());
        QCOMPARE(s.getInt("minecraft/ram/min"), 512);
        QCOMPARE(s.getInt("minecraft/ram/max"), 4096);
        QVERIFY(!s.has("memory"));
        QCOMPARE(s.schemaVersion(), OpenBlock::SettingsSchemaVersion);
    }

    void migration1to2() {
        const QString f = m_dir.filePath("old1.json");
        QJsonObject old{{"offlineMode", true}, {"schemaVersion", 1}};
        QVERIFY(FS::atomicWrite(f, QJsonDocument(old).toJson()));
        Settings s(f);
        QVERIFY(s.load());
        QCOMPARE(s.getBool("network/forceOfflineMode"), true);
        QVERIFY(!s.has("offlineMode"));
    }

    void corruptFileDoesNotCrash() {
        const QString f = m_dir.filePath("corrupt.json");
        QVERIFY(FS::atomicWrite(f, "{ this is not json", nullptr));
        Settings s(f);
        const bool ok = s.load();
        QVERIFY(!ok);
        // Store still usable with defaults.
        QCOMPARE(s.getInt("x", 3), 3);
        // Corrupt file backed up.
        QVERIFY(FS::isFile(f + ".corrupt"));
    }

    void childOverridesParent() {
        Settings global(m_dir.filePath("global.json"));
        global.load();
        global.set("java/path", "/usr/bin/java");
        global.set("ram/max", 2048);

        Settings child({}, &global);  // in-memory child
        QCOMPARE(child.getString("java/path"), QStringLiteral("/usr/bin/java"));
        child.set("ram/max", 8192);
        QCOMPARE(child.getInt("ram/max"), 8192);
        QCOMPARE(global.getInt("ram/max"), 2048);  // parent untouched
        child.remove("ram/max");
        QCOMPARE(child.getInt("ram/max"), 2048);  // falls back again
        // 2 settings + schemaVersion key inserted by load()
        QCOMPARE(child.effectiveValues().size(), 3);
    }

    void changeSignals() {
        Settings s({});
        int changed = 0;
        QString lastKey;
        QObject::connect(&s, &Settings::settingChanged,
                         [&](const QString& key, const QVariant&) {
                             ++changed;
                             lastKey = key;
                         });
        s.set("k", 1);
        QCOMPARE(changed, 1);
        QCOMPARE(lastKey, QStringLiteral("k"));
        s.remove("k");
        QCOMPARE(changed, 1);  // remove() emits settingRemoved, not settingChanged
    }
};

QTEST_MAIN(SettingsTest)
#include "SettingsTest.moc"
