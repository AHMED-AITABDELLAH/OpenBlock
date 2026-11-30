// tests/modplatform/ModPlatformTest.cpp — pack import/export for every supported
// format (synthetic zips from fixtures) + Modrinth v2 API against the real service.
// (JSON payloads live in tests/fixtures/packs/ — moc's preprocessor mishandles
// large raw strings inside Q_OBJECT test classes.)
#include <QtTest/QtTest>

#include "core/FileSystem.h"
#include "core/Json.h"
#include "core/Paths.h"
#include "minecraft/Instance.h"
#include "minecraft/InstanceList.h"
#include "modplatform/ModrinthAPI.h"
#include "modplatform/PackExport.h"
#include "modplatform/PackImport.h"
#include "net/Net.h"

#include <QDir>
#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::ModPlatform;

class ModPlatformTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    QString makePackZip(const QString& name, const QString& zipName) {
        const QString src =
            QStringLiteral(OPENBLOCK_FIXTURES_DIR) + QStringLiteral("/packs/") + name;
        const QString staging = m_dir.filePath(name + QStringLiteral("-stage"));
        const bool copied = FS::copyDirectoryRecursive(src, staging);
        const QString zip = m_dir.filePath(zipName);
        const bool zipped = FS::createZipFromDir(staging, zip, nullptr, {});
        const QStringList zipEntries = FS::listZipEntries(zip);
        if (!copied || !zipped || zipEntries.isEmpty()) {
            qWarning() << "makePackZip FAILED:" << name << "copied" << copied
                       << "zipped" << zipped << "entries" << zipEntries.size()
                       << "src" << src << "srcExists" << QDir(src).exists();
        }
        return zip;
    }

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void modrinthSearchReal() {
        QString err;
        const QList<ModrinthSearchResult> results = ModrinthAPI::search(
            QStringLiteral("sodium"), {QStringLiteral("categories:fabric"),
                                       QStringLiteral("versions:1.20.4"),
                                       QStringLiteral("project_type:mod")},
            5, &err);
        if (results.isEmpty()) {
            QSKIP(qPrintable(err));
        }
        QVERIFY(results.first().projectId.length() == 8);
        QVERIFY(!results.first().title.isEmpty());
        const ModrinthVersion v =
            ModrinthAPI::latestVersion(results.first().projectId, QStringLiteral("fabric"),
                                       QStringLiteral("1.20.4"), &err);
        QVERIFY2(!v.versionId.isEmpty(), qPrintable(err));
        QVERIFY(!v.files.isEmpty());
        QVERIFY(v.files.first().sha1.length() == 40);
        QVERIFY(v.files.first().url.startsWith(QStringLiteral("https://cdn.modrinth.com/")));
    }

    void modrinthPackImport() {
        const QString zip = makePackZip(QStringLiteral("mrpack"),
                                        QStringLiteral("pack.mrpack"));
        QVERIFY(PackImport::isModrinthPack(zip));
        const ImportResult r = PackImport::importFromZip(zip, QStringLiteral("mrpack-test"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(r.loaderDescription.contains(QStringLiteral("Fabric")));
        QCOMPARE(r.pendingDownloads.size(), 1);
        QCOMPARE(r.pendingDownloads.first().sha1,
                 QStringLiteral("deadbeef00000000000000000000000000000000"));
        QVERIFY(FS::isFile(Paths::instanceDir("mrpack-test") +
                           QStringLiteral("/minecraft/config/opts.txt")));
        const Minecraft::Instance inst(Paths::instanceDir("mrpack-test"));
        QVERIFY(inst.isValid());
        QCOMPARE(inst.componentUids().size(), 1);
        QCOMPARE(inst.id(), QStringLiteral("1.20.4"));
    }

    void curseForgePackImport() {
        const QString zip = makePackZip(QStringLiteral("cf"), QStringLiteral("cfpack.zip"));
        QVERIFY(PackImport::isCurseForgePack(zip));
        const ImportResult r = PackImport::importFromZip(zip, QStringLiteral("cf-test"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.mcVersion, QStringLiteral("1.20.4"));
        QVERIFY(r.loaderDescription.contains(QStringLiteral("Forge")));
        QVERIFY(!r.warnings.isEmpty());
        QVERIFY(FS::isFile(Paths::instanceDir("cf-test") +
                           QStringLiteral("/minecraft/config/cf.txt")));
    }

    void multiMcPackImport() {
        const QString zip = makePackZip(QStringLiteral("mmc"), QStringLiteral("mmc.zip"));
        QVERIFY(PackImport::isMultiMcPack(zip));
        const ImportResult r = PackImport::importFromZip(zip, QStringLiteral("mmc-test"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.mcVersion, QStringLiteral("1.20.4"));
        QCOMPARE(r.displayName, QStringLiteral("MMCPack"));
        QVERIFY(FS::isFile(Paths::instanceDir("mmc-test") +
                           QStringLiteral("/minecraft/servers.dat")));
    }

    void technicPackImport() {
        const QString zip =
            makePackZip(QStringLiteral("technic"), QStringLiteral("technic.zip"));
        QVERIFY(PackImport::isTechnicPack(zip));
        const ImportResult r = PackImport::importFromZip(zip, QStringLiteral("technic-test"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.mcVersion, QStringLiteral("1.12.2"));
        QVERIFY(FS::isFile(Paths::instanceDir("technic-test") +
                           QStringLiteral("/minecraft/mods/technic-mod.jar")));
    }

    void nativeBundleRoundtrip() {
        // Create an instance, export as native bundle, wipe instances, import with
        // the network BLOCKED, verify the instance is complete (air-gap transfer).
        Minecraft::InstanceList list;
        Minecraft::Instance* inst =
            list.create(QStringLiteral("bundle-src"), QStringLiteral("1.20.4"),
                        QStringLiteral("Bundle Source"), nullptr);
        QVERIFY(inst);
        QVERIFY(FS::atomicWrite(inst->clientJarPath(), QByteArray("fake-client-jar")));
        QVERIFY(FS::atomicWrite(inst->minecraftDir() + QStringLiteral("/config/settings.conf"),
                                QByteArray("alpha=1")));

        PackExport::Options options;
        options.instancePath = inst->folderPath();
        options.format = PackExport::Format::NativeBundle;
        options.outputPath = m_dir.filePath("bundle.zip");
        QVERIFY2(PackExport::exportInstance(options, nullptr),
                 qPrintable(options.warnings.join(u", ")));

        const QString savedInstances = Paths::instancesDir();
        QVERIFY(FS::removeDirectoryRecursive(savedInstances));
        QVERIFY(FS::ensureDirectoryExists(savedInstances));
        Net::NetJob::setForcedOffline(true);  // acceptance: import without network
        const ImportResult r = PackImport::importFromZip(options.outputPath,
                                                         QStringLiteral("bundle-import"));
        Net::NetJob::setForcedOffline(false);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.mcVersion, QStringLiteral("1.20.4"));
        QVERIFY(FS::isFile(Paths::instanceDir("bundle-import") +
                           QStringLiteral("/minecraft/client.jar")));
        QVERIFY(FS::isFile(Paths::instanceDir("bundle-import") +
                           QStringLiteral("/minecraft/config/settings.conf")));
    }

    void modrinthExportFormat() {
        Minecraft::InstanceList list;
        Minecraft::Instance* inst =
            list.create(QStringLiteral("export-mrpack"), QStringLiteral("1.20.4"),
                        QStringLiteral("Export"), nullptr);
        QVERIFY(inst);
        QList<QByteArray> patches;
        patches.append(QByteArray("{\"id\":\"fabric-loader\",\"inheritsFrom\":\"1.20.4\"}"));
        inst->setComponentPatches({QStringLiteral("fabric-loader")},
                                  {QStringLiteral("0.15.6")}, patches);
        QVERIFY(FS::atomicWrite(inst->minecraftDir() + QStringLiteral("/mods/a.jar"),
                                QByteArray("mod")));

        PackExport::Options options;
        options.instancePath = inst->folderPath();
        options.format = PackExport::Format::Modrinth;
        options.outputPath = m_dir.filePath("export.mrpack");
        QVERIFY(PackExport::exportInstance(options, nullptr));
        QVERIFY(PackImport::isModrinthPack(options.outputPath));
        bool ok = false;
        const QString indexEntry =
            FS::findZipEntry(options.outputPath, QStringLiteral("modrinth.index.json"), &ok);
        QVERIFY(ok);
        const QByteArray index = FS::readZipEntry(options.outputPath, indexEntry, &ok);
        QVERIFY(ok);
        const QJsonObject obj = Json::parseObject(index);
        QCOMPARE(obj.value(u"dependencies").toObject().value(u"fabric-loader").toString(),
                 QStringLiteral("0.15.6"));
        const QStringList entries = FS::listZipEntries(options.outputPath);
        QVERIFY(entries.contains(QStringLiteral("export-mrpack/overrides/mods/a.jar")));
    }

    void unknownFormatFailsCleanly() {
        const QString zip = makePackZip(QStringLiteral("unknown"), QStringLiteral("u.zip"));
        const ImportResult r = PackImport::importFromZip(zip, QStringLiteral("nope"));
        QVERIFY(!r.ok);
        QVERIFY(r.error.contains(QStringLiteral("Unrecognized")));
    }
};

QTEST_MAIN(ModPlatformTest)
#include "ModPlatformTest.moc"
