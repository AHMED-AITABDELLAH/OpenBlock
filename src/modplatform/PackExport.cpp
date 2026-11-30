// modplatform/PackExport.cpp
#include "PackExport.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../minecraft/Instance.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace OpenBlock::ModPlatform {

bool PackExport::exportInstance(Options options, QString* error) {
    Minecraft::Instance inst(options.instancePath);
    if (!inst.isValid()) {
        if (error) *error = QStringLiteral("Not a valid instance folder");
        return false;
    }
    if (options.format == Format::NativeBundle) {
        // Full instance zip (libraries/assets included for air-gap transfer).
        return FS::createZipFromDir(options.instancePath, options.outputPath, error,
                                    FS::fileNameOf(options.instancePath));
    }

    // Modrinth / CurseForge: manifest + overrides only (their format rules).
    const QString staging = Paths::tmpDir() + QStringLiteral("/packexport-%1-%2")
                                               .arg(QCoreApplication::applicationPid())
                                               .arg(qHash(options.instancePath));
    FS::removeDirectoryRecursive(staging);
    FS::ensureDirectoryExists(staging + QStringLiteral("/overrides"));

    // Copy user content (mods/config/saves/resourcepacks/shaderpacks) into overrides.
    for (const QString& sub :
         {QStringLiteral("mods"), QStringLiteral("config"), QStringLiteral("saves"),
          QStringLiteral("resourcepacks"), QStringLiteral("shaderpacks")}) {
        const QString src = inst.minecraftDir() + u'/' + sub;
        if (FS::isDirectory(src)) {
            FS::copyDirectoryRecursive(src, staging + QStringLiteral("/overrides/") + sub);
        }
    }

    const QString mcVersion = inst.id();
    if (options.format == Format::Modrinth) {
        QJsonObject index;
        index.insert(u"formatVersion", 1);
        index.insert(u"game", QStringLiteral("minecraft"));
        index.insert(u"name", inst.name());
        QJsonArray versionArr;
        versionArr.append(QJsonArray{QStringLiteral("minecraft"), mcVersion});
        QJsonObject game;
        game.insert(u"versions", versionArr);
        index.insert(u"game", game);
        QJsonObject deps;
        const QStringList uids = inst.componentUids();
        const QStringList versions = inst.componentVersions();
        for (int i = 0; i < uids.size(); ++i) {
            if (uids[i] == QStringLiteral("fabric-loader") ||
                uids[i] == QStringLiteral("quilt-loader")) {
                deps.insert(uids[i], versions[i]);
            }
        }
        index.insert(u"dependencies", deps);
        index.insert(u"files", QJsonArray{});  // env-aware files listed by the UI flow
        FS::atomicWrite(staging + QStringLiteral("/modrinth.index.json"),
                        QJsonDocument(index).toJson(QJsonDocument::Indented));
    } else {
        QJsonObject manifest;
        manifest.insert(u"minecraft",
                        QJsonArray{QJsonObject{
                            {QStringLiteral("version"), mcVersion},
                            {QStringLiteral("modLoaders"),
                             QJsonArray{}}}});
        manifest.insert(u"manifestType", QStringLiteral("minecraftModpack"));
        manifest.insert(u"manifestVersion", 1);
        manifest.insert(u"name", inst.name());
        manifest.insert(u"files", QJsonArray{});
        manifest.insert(u"overrides", QStringLiteral("overrides"));
        FS::atomicWrite(staging + QStringLiteral("/manifest.json"),
                        QJsonDocument(manifest).toJson(QJsonDocument::Indented));
        if (options.format == Format::CurseForge) {
        options.warnings.append(QStringLiteral(
                "CurseForge export lists no project files (files[] requires CurseForge "
                "project IDs; mods are shipped in overrides instead)."));
        }
    }
    const bool ok = FS::createZipFromDir(staging, options.outputPath, error,
                                         FS::fileNameOf(options.instancePath));
    FS::removeDirectoryRecursive(staging);
    return ok;
}

}  // namespace OpenBlock::ModPlatform
