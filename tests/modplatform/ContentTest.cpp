// tests/modplatform/ContentTest.cpp — mods metadata (fabric/forge jar layouts),
// worlds (synthetic level.dat), servers.dat add/read, packs, screenshots.
#include <QtTest/QtTest>

#include "core/FileSystem.h"
#include "core/Paths.h"
#include "modplatform/ContentStorage.h"

#include <QFile>
#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::Content;

class ContentTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    /// Build a jar-like zip from a staging dir.
    QString makeJar(const QString& stagingDir, const QString& jarPath) {
        if (!FS::createZipFromDir(stagingDir, jarPath, nullptr, {})) return {};
        return jarPath;
    }

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void fabricModParsing() {
        const QString staging = m_dir.filePath("mod-fabric");
        FS::ensureDirectoryExists(staging);
        FS::atomicWrite(staging + "/fabric.mod.json", R"({
            "id": "testmod",
            "version": "1.2.3",
            "name": "Test Mod",
            "depends": {"fabricloader": ">=0.15", "minecraft": "~1.20.4"}
        })");
        const QString jar = makeJar(staging, Paths::runtimesDir() + "/../testmod.jar");
        QVERIFY(!jar.isEmpty());
        const ModInfo info = Mods::parseModJar(jar);
        QCOMPARE(info.loader, QStringLiteral("fabric"));
        QCOMPARE(info.modId, QStringLiteral("testmod"));
        QCOMPARE(info.version, QStringLiteral("1.2.3"));
        QCOMPARE(info.name, QStringLiteral("Test Mod"));
        QVERIFY(info.dependencies.contains(QStringLiteral("minecraft")));
        QVERIFY(info.enabled);
        // Scan + disable/enable.
        const QString modsDir = m_dir.filePath("mods");
        FS::ensureDirectoryExists(modsDir);
        FS::moveFile(jar, modsDir + "/testmod.jar");
        QCOMPARE(Mods::scan(modsDir).size(), 1);
        QVERIFY(Mods::setEnabled(modsDir + "/testmod.jar", false));
        QVERIFY(QFile::exists(modsDir + "/testmod.jar.disabled"));
        QVERIFY(!Mods::scan(modsDir).first().enabled);
        QVERIFY(Mods::setEnabled(modsDir + "/testmod.jar.disabled", true));
        QVERIFY(QFile::exists(modsDir + "/testmod.jar"));
    }

    void forgeModParsing() {
        const QString staging = m_dir.filePath("mod-forge");
        FS::ensureDirectoryExists(staging);
        FS::ensureDirectoryExists(staging + "/META-INF");
        FS::atomicWrite(staging + "/META-INF/mods.toml",
                        "modLoader=\"javafml\"\n[[mods]]\nmodId=\"forgemod\"\n"
                        "version=\"2.0\"\ndisplayName=\"Forge Mod\"\n");
        const QString jar = makeJar(staging, m_dir.filePath("forgemod.jar"));
        QVERIFY(!jar.isEmpty());
        const ModInfo info = Mods::parseModJar(jar);
        QCOMPARE(info.loader, QStringLiteral("forge"));
        QCOMPARE(info.modId, QStringLiteral("forgemod"));
        QCOMPARE(info.version, QStringLiteral("2.0"));
        QCOMPARE(info.name, QStringLiteral("Forge Mod"));
    }

    void worldsLevelDat() {
        // Build a synthetic level.dat via our own NBT writer (like a real world).
        auto root = NBT::Writer::makeCompound();
        auto data = NBT::Writer::makeCompound();
        data->compound.insert("LevelName", NBT::Writer::str("My Test World"));
        data->compound.insert("LastPlayed", NBT::Writer::longValue(1700000000000LL));
        data->compound.insert("GameType", NBT::Writer::integer(1));
        auto version = NBT::Writer::makeCompound();
        version->compound.insert("Name", NBT::Writer::str("1.20.4"));
        data->compound.insert("Version", version);
        root->compound.insert("Data", data);
        const QString worldDir = m_dir.filePath("worlds/Test World");
        FS::ensureDirectoryExists(worldDir);
        QVERIFY(FS::atomicWrite(worldDir + "/level.dat",
                                NBT::Writer::writeGzip(QString(), root)));
        const WorldInfo info = Worlds::parseWorld(worldDir);
        QCOMPARE(info.levelName, QStringLiteral("My Test World"));
        QCOMPARE(info.gameMode, 1);
        QCOMPARE(info.version, QStringLiteral("1.20.4"));
        QCOMPARE(info.lastPlayed.toMSecsSinceEpoch(), qint64(1700000000000));
        QCOMPARE(Worlds::scan(m_dir.filePath("worlds")).size(), 1);
        // Backup + restore.
        const QString backupZip =
            Worlds::backup(worldDir, m_dir.filePath("backups"));
        QVERIFY(!backupZip.isEmpty());
        QVERIFY(FS::isFile(backupZip));
        QVERIFY(Worlds::restore(backupZip, m_dir.filePath("restored")));
        QVERIFY(FS::isFile(m_dir.filePath("restored/Test World/level.dat")));
    }

    void serversDatReadWrite() {
        const QString mcDir = m_dir.filePath("mc-instance");
        FS::ensureDirectoryExists(mcDir);
        ServerEntry entry;
        entry.name = QStringLiteral("My Server");
        entry.address = QStringLiteral("mc.myserver.net");
        entry.port = 25565;
        QVERIFY(Servers::addOrUpdate(mcDir, entry));
        QList<ServerEntry> list = Servers::read(mcDir);
        QCOMPARE(list.size(), 1);
        QCOMPARE(list.first().name, QStringLiteral("My Server"));
        QCOMPARE(list.first().address, QStringLiteral("mc.myserver.net"));
        // Add second + update first (address-keyed replace).
        ServerEntry second;
        second.name = QStringLiteral("Other");
        second.address = QStringLiteral("play.other.org");
        second.port = 25566;
        QVERIFY(Servers::addOrUpdate(mcDir, second));
        entry.name = QStringLiteral("My Server Updated");
        QVERIFY(Servers::addOrUpdate(mcDir, entry));
        list = Servers::read(mcDir);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.first().name, QStringLiteral("My Server Updated"));
    }

    void serversDatFixtureParse() {
        // The Python-generated servers.dat fixture parses the same way.
        const QString mcDir = m_dir.filePath("mc-fixture");
        FS::ensureDirectoryExists(mcDir);
        QVERIFY(FS::atomicWrite(mcDir + "/servers.dat",
                                FS::readBinaryFile(QStringLiteral(OPENBLOCK_FIXTURES_DIR) +
                                                   "/nbt/servers.dat")));
        const QList<ServerEntry> list = Servers::read(mcDir);
        QCOMPARE(list.size(), 2);
        QCOMPARE(list.first().address, QStringLiteral("mc.example.com"));
        QCOMPARE(list.first().port, quint16(25565));
    }

    void packsAndScreenshots() {
        // Resource pack zip with pack.mcmeta.
        const QString staging = m_dir.filePath("pack-src");
        FS::ensureDirectoryExists(staging);
        FS::atomicWrite(staging + "/pack.mcmeta", R"({"pack":{"pack_format":22,"description":"A test pack"}})");
        FS::atomicWrite(staging + "/assets/marker.txt", "x");
        const QString packDir = Paths::root() + "/resourcepacks";
        FS::ensureDirectoryExists(packDir);
        QVERIFY(!makeJar(staging, packDir + "/testpack.zip").isEmpty());
        const QList<PackInfo> packs = Packs::scanResourcePacks(packDir);
        QCOMPARE(packs.size(), 1);
        QCOMPARE(packs.first().description, QStringLiteral("A test pack"));
        // Shader pack detection via shaders/ folder marker.
        const QString shaderDir = Paths::root() + "/shaderpacks";
        FS::ensureDirectoryExists(shaderDir);
        FS::atomicWrite(staging + "/shaders/composite.fsh", "void main(){}");
        QVERIFY(!makeJar(staging, shaderDir + "/bloom.zip").isEmpty());
        QCOMPARE(Packs::scanShaderPacks(shaderDir).size(), 1);
        // Screenshots.
        FS::ensureDirectoryExists(Paths::screenshotsDir());
        QVERIFY(FS::atomicWrite(Paths::screenshotsDir() + "/2026-11-30_01.png",
                                QByteArray("\x89PNG\r\n", 5)));
        QCOMPARE(Screenshots::scan(Paths::screenshotsDir()).size(), 1);
    }
};

QTEST_MAIN(ContentTest)
#include "ContentTest.moc"
