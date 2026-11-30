// modplatform/PackImport.cpp
#include "PackImport.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Logging.h"
#include "../minecraft/InstanceList.h"
#include "../core/Paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QRegularExpression>
#include <QTimer>

#include "../net/Net.h"
#include "LoaderMeta.h"

namespace OpenBlock::ModPlatform {

namespace {

QString tempExtractDir(const QString& zipPath) {
    return Paths::tmpDir() + QStringLiteral("/packimport-%1-%2")
               .arg(QCoreApplication::applicationPid())
               .arg(qHash(zipPath));
}

}  // namespace

bool PackImport::isModrinthPack(const QString& zipPath) {
    return !FS::findZipEntry(zipPath, QStringLiteral("modrinth.index.json")).isEmpty();
}

bool PackImport::isCurseForgePack(const QString& zipPath) {
    return !FS::findZipEntry(zipPath, QStringLiteral("manifest.json")).isEmpty();
}

bool PackImport::isMultiMcPack(const QString& zipPath) {
    return !FS::findZipEntry(zipPath, QStringLiteral("mmc-pack.json")).isEmpty();
}

bool PackImport::isTechnicPack(const QString& zipPath) {
    return !FS::findZipEntry(zipPath, QStringLiteral("pack.json")).isEmpty();
}

bool PackImport::isNativeBundle(const QString& zipPath) {
    return !FS::findZipEntry(zipPath, QStringLiteral("instance.json")).isEmpty();
}

namespace {
/// Read a manifest-style entry tolerating a single top-level prefix folder.
QByteArray readManifestEntry(const QString& zipPath, const QString& fileName, bool* ok) {
    if (ok) *ok = false;
    const QString entry = FS::findZipEntry(zipPath, fileName);
    if (entry.isEmpty()) return {};
    return FS::readZipEntry(zipPath, entry, ok);
}
}  // namespace

ImportResult PackImport::finishImport(const QString& folderName, const QString& displayName,
                                      const QString& mcVersion,
                                      const QList<QByteArray>& patchJsons,
                                      const QStringList& patchUids,
                                      const QStringList& patchVersions,
                                      ImportResult result) {
    Minecraft::InstanceList list;
    Minecraft::Instance* inst =
        list.create(folderName, mcVersion, displayName, &result.error);
    if (!inst) {
        result.ok = false;
        return result;
    }
    if (!patchUids.isEmpty()) {
        inst->setComponentPatches(patchUids, patchVersions, patchJsons);
    }
    inst->saveMetadata();
    result.folderName = folderName;
    result.displayName = displayName;
    result.mcVersion = mcVersion;
    result.ok = true;
    OBLOG_INFO("import", QStringLiteral("Imported pack as instance %1 (%2)")
                             .arg(folderName, mcVersion));
    return result;
}

ImportResult PackImport::importModrinth(const QString& zipPath, const QString& folderName) {
    ImportResult result;
    bool ok = false;
    const QByteArray indexJson = readManifestEntry(zipPath, QStringLiteral("modrinth.index.json"), &ok);
    if (!ok) {
        result.error = QStringLiteral("modrinth.index.json missing");
        return result;
    }
    const QJsonObject index = Json::parseObject(indexJson, &result.error);
    if (index.isEmpty()) return result;

    // Real mrpack schema: "dependencies": {"minecraft": "1.20.4", "fabric-loader": "..."}
    const QJsonObject deps = Json::getObject(index, "dependencies");
    const QString mcVersion = Json::getString(deps, "minecraft");
    if (mcVersion.isEmpty()) {
        result.error = QStringLiteral("Pack has no minecraft version");
        return result;
    }
    QList<QByteArray> patches;
    QStringList uids, versions;
    for (auto it = deps.begin(); it != deps.end(); ++it) {
        const QString uid = it.key();
        const QString ver = it.value().toString();
        // Fetch the loader profile patch (fabric/quilt meta) for known uids.
        if (uid == QStringLiteral("fabric-loader") || uid == QStringLiteral("quilt-loader")) {
            const bool isFabric = uid == QStringLiteral("fabric-loader");
            const QString url = isFabric
                                    ? QStringLiteral("https://meta.fabricmc.net/v2/versions/"
                                                     "loader/%1/%2/profile/json")
                                          .arg(mcVersion, ver)
                                    : QStringLiteral("https://meta.quiltmc.org/v3/versions/"
                                                     "loader/%1/%2/profile/json")
                                          .arg(mcVersion, ver);
            QString err;
            const QByteArray patch = [&] {
                Net::RequestSpec spec;
                spec.url = QUrl(url);
                spec.cacheMode = Net::CacheMode::Default;
                Net::NetRequest req(spec);
                QEventLoop loop;
                QObject::connect(&req, &Task::finished, [&](bool) { loop.quit(); });
                QTimer::singleShot(60000, &loop, &QEventLoop::quit);
                req.start();
                loop.exec();
                return req.succeeded() ? req.data() : QByteArray();
            }();
            if (patch.isEmpty()) {
                result.warnings << QStringLiteral("Loader %1 %2 patch fetch failed")
                                       .arg(uid, ver);
                continue;
            }
            patches.push_back(patch);
            uids << uid;
            versions << ver;
            result.loaderDescription =
                QStringLiteral("%1 %2").arg(isFabric ? QStringLiteral("Fabric") : QStringLiteral("Quilt"), ver);
        }
    }
    // Env-aware file downloads: "files" array.
    for (const QJsonValue& fv : Json::getArray(index, "files")) {
        const QJsonObject f = fv.toObject();
        const QString env = Json::getString(Json::getObject(f, "env"), "client");
        if (env == QStringLiteral("unsupported")) continue;
        for (const QJsonValue& d : Json::getArray(f, "downloads")) {
            ImportResult::PendingDownload pd;
            pd.url = d.toString();
            pd.sha1 = Json::getString(Json::getObject(f, "hashes"), "sha1");
            pd.size = Json::getInt64(f, "size");
            pd.destPath = Json::getString(f, "path");
            result.pendingDownloads.push_back(pd);
            break;
        }
    }
    ImportResult created =
        finishImport(folderName, Json::getString(index, "name", folderName), mcVersion,
                     patches, uids, versions, result);
    // Extract overrides/ into the instance minecraft dir (strip the prefix).
    const QString instanceMcDir =
        Paths::instanceDir(folderName) + QStringLiteral("/minecraft");
    const QStringList entries = FS::listZipEntries(zipPath);
    for (const QString& entry : entries) {
        const QString prefix = QStringLiteral("overrides/");
        if (!entry.startsWith(prefix) || entry.endsWith(u'/')) continue;
        const QString rel = entry.mid(prefix.size());
        if (!FS::extractZipEntry(zipPath, entry, instanceMcDir + u'/' + rel, &result.error))
            return result;
    }
    return created;
}

ImportResult PackImport::importCurseForge(const QString& zipPath, const QString& folderName) {
    ImportResult result;
    bool ok = false;
    const QByteArray manifestJson = readManifestEntry(zipPath, QStringLiteral("manifest.json"), &ok);
    if (!ok) {
        result.error = QStringLiteral("manifest.json missing");
        return result;
    }
    const QJsonObject manifest = Json::parseObject(manifestJson, &result.error);
    if (manifest.isEmpty()) return result;
    // Real CF schema: "minecraft": {"version": "...", "modLoaders": [...]}
    const QJsonObject minecraftObj = Json::getObject(manifest, "minecraft");
    const QString mcVersion = Json::getString(minecraftObj, "version");
    if (mcVersion.isEmpty()) {
        result.error = QStringLiteral("Pack has no minecraft version");
        return result;
    }
    const QJsonArray modloader = Json::getArray(minecraftObj, "modLoaders");
    QList<QByteArray> patches;
    QStringList uids, versions;
    if (!modloader.isEmpty()) {
        const QJsonObject ml = modloader.first().toObject();
        const QString id = Json::getString(ml, "id");     // "forge-49.0.30"
        const QString loader = id.section(u'-', 0, 0);
        const QString ver = id.section(u'-', 1);
        if (loader == QStringLiteral("forge")) {
            result.loaderDescription = QStringLiteral("Forge %1").arg(ver);
            result.warnings << QStringLiteral(
                "Forge %1 requires the installer processors — run 'Install loader' "
                "on the new instance (needs network).").arg(ver);
        } else if (loader == QStringLiteral("fabric")) {
            QString err;
            QByteArray patch;
            if (LoaderMeta::fabricPatch(mcVersion, ver, &patch, &err)) {
                patches.push_back(patch);
                uids << QStringLiteral("fabric-loader");
                versions << ver;
                result.loaderDescription = QStringLiteral("Fabric %1").arg(ver);
            } else {
                result.warnings << QStringLiteral("Fabric patch fetch failed: %1").arg(err);
            }
        }
        Q_UNUSED(loader);
    }
    // Extract overrides/ into the instance after creation.
    result.folderName = folderName;
    result.displayName = Json::getString(manifest, "name", folderName);
    // Extract the whole zip to a staging dir; overrides/ moves into the instance.
    const QString staging = tempExtractDir(zipPath);
    if (!FS::extractZip(zipPath, staging, &result.error)) return result;
    // Project files need the CurseForge API (projectID/fileID) — queued as warnings
    // when no API key is configured.
    const QJsonArray files = Json::getArray(manifest, "files");
    if (!files.isEmpty()) {
        result.warnings << QStringLiteral(
            "%1 CurseForge project file(s) require the CurseForge API (Settings → APIs) "
            "or will be fetched on first launch.").arg(files.size());
    }
    // Create instance (with the manifest display name), then move overrides.
    ImportResult created = finishImport(folderName, result.displayName, mcVersion, patches,
                                        uids, versions, result);
    const QString overrides = staging + QStringLiteral("/overrides");
    if (FS::isDirectory(overrides)) {
        FS::copyDirectoryRecursive(overrides,
                                   Paths::instanceDir(folderName) + QStringLiteral("/minecraft"));
    }
    // Modrinth-style "overrides" folder also supported by CF packs? CF uses overrides/.
    FS::removeDirectoryRecursive(staging);
    return created;
}

ImportResult PackImport::importMultiMc(const QString& zipPath, const QString& folderName) {
    ImportResult result;
    bool ok = false;
    const QByteArray packJson = readManifestEntry(zipPath, QStringLiteral("mmc-pack.json"), &ok);
    if (!ok) {
        result.error = QStringLiteral("mmc-pack.json missing");
        return result;
    }
    const QJsonObject pack = Json::parseObject(packJson, &result.error);
    if (pack.isEmpty()) return result;
    QString mcVersion;
    QList<QByteArray> patches;
    QStringList uids, versions;
    for (const QJsonValue& v : Json::getArray(pack, "components")) {
        const QJsonObject c = v.toObject();
        const QString uid = Json::getString(c, "uid");
        const QString version = Json::getString(c, "version");
        if (uid == QStringLiteral("net.minecraft")) {
            mcVersion = version;
        } else if (uid == QStringLiteral("net.fabricmc.fabric-loader") ||
                   uid == QStringLiteral("org.quiltmc.quilt-loader")) {
            const bool fabric = uid.startsWith(QStringLiteral("net.fabricmc"));
            QString err;
            QByteArray patch;
            const bool got =
                fabric ? LoaderMeta::fabricPatch(mcVersion, version, &patch, &err)
                       : LoaderMeta::quiltPatch(mcVersion, version, &patch, &err);
            if (got) {
                patches.push_back(patch);
                uids << (fabric ? QStringLiteral("fabric-loader")
                                : QStringLiteral("quilt-loader"));
                versions << version;
                result.loaderDescription =
                    QStringLiteral("%1 %2").arg(fabric ? QStringLiteral("Fabric") : QStringLiteral("Quilt"), version);
            } else {
                result.warnings << QStringLiteral("Loader patch fetch failed: %1").arg(err);
            }
        } else if (uid == QStringLiteral("net.minecraftforge")) {
            result.loaderDescription = QStringLiteral("Forge %1").arg(version);
            result.warnings << QStringLiteral(
                "Forge %1 requires the installer processors (Install loader).").arg(version);
        }
    }
    if (mcVersion.isEmpty()) {
        result.error = QStringLiteral("Pack has no net.minecraft component");
        return result;
    }
    ImportResult created =
        finishImport(folderName, folderName, mcVersion, patches, uids, versions, result);
    // Extract instance.cfg + .minecraft contents.
    const QString staging = tempExtractDir(zipPath);
    if (FS::extractZip(zipPath, staging, &result.error)) {
        // The zip may contain a single top-level folder or raw contents.
        QString root = staging;
        if (!FS::isFile(staging + QStringLiteral("/instance.cfg"))) {
            const auto entries = FS::listDirectory(staging, {}, true, true);
            if (entries.size() == 1 && entries.first().path.endsWith(u'/') == false &&
                FS::isDirectory(entries.first().path)) {
                root = entries.first().path;
            }
        }
        const QString dotMinecraft = root + QStringLiteral("/.minecraft");
        if (FS::isDirectory(dotMinecraft)) {
            FS::copyDirectoryRecursive(
                dotMinecraft, Paths::instanceDir(folderName) + QStringLiteral("/minecraft"));
        }
        // Preserve instance.cfg settings like groups.
        const QByteArray cfg = FS::readBinaryFile(root + QStringLiteral("/instance.cfg"));
        if (!cfg.isEmpty()) {
            static const QRegularExpression nameRe(QStringLiteral("name=([^\\n]+)"));
            const QRegularExpressionMatch m = nameRe.match(QString::fromUtf8(cfg));
            if (m.hasMatch()) {
                created.displayName = m.captured(1).trimmed();
                // Persist the parsed name into the instance metadata too.
                Minecraft::Instance inst(Paths::instanceDir(folderName));
                if (inst.isValid()) {
                    inst.setName(created.displayName);
                    inst.saveMetadata();
                }
            }
        }
    }
    FS::removeDirectoryRecursive(staging);
    return created;
}

ImportResult PackImport::importTechnic(const QString& zipPath, const QString& folderName) {
    ImportResult result;
    bool ok = false;
    const QByteArray packJson = readManifestEntry(zipPath, QStringLiteral("pack.json"), &ok);
    if (!ok) {
        result.error = QStringLiteral("pack.json missing");
        return result;
    }
    const QJsonObject pack = Json::parseObject(packJson, &result.error);
    if (pack.isEmpty()) return result;
    // Technic packs: {"minecraft": {"version": "1.12.2", ...}, "forge": {...}}
    const QJsonObject mc = Json::getObject(pack, "minecraft");
    QString mcVersion = Json::getString(mc, "version");
    if (mcVersion.isEmpty()) mcVersion = Json::getString(pack, "minecraftVersion");
    if (mcVersion.isEmpty()) {
        result.error = QStringLiteral("Pack has no minecraft version");
        return result;
    }
    const QJsonObject forge = Json::getObject(pack, "forge");
    if (!forge.isEmpty()) {
        const QString forgeVersion = Json::getString(forge, "version");
        if (!forgeVersion.isEmpty()) {
            result.loaderDescription = QStringLiteral("Forge %1").arg(forgeVersion);
            result.warnings << QStringLiteral(
                "Forge %1 requires the installer processors (Install loader).").arg(forgeVersion);
        }
    }
    ImportResult created =
        finishImport(folderName, folderName, mcVersion, {}, {}, {}, result);
    const QString staging = tempExtractDir(zipPath);
    if (FS::extractZip(zipPath, staging, &result.error)) {
        const QString root = staging;
        // Technic modpack zips contain mods/, config/, bin/ at the root.
        for (const QString& sub : {QStringLiteral("mods"), QStringLiteral("config"),
                                   QStringLiteral("resourcepacks")}) {
            if (FS::isDirectory(root + u'/' + sub)) {
                FS::copyDirectoryRecursive(root + u'/' + sub,
                                           Paths::instanceDir(folderName) +
                                               QStringLiteral("/minecraft/") + sub);
            }
        }
    }
    FS::removeDirectoryRecursive(staging);
    return created;
}

ImportResult PackImport::importNative(const QString& zipPath, const QString& folderName) {
    ImportResult result;
    // Native bundle: full instance zip with instance.json + everything. The zip may
    // be prefixed with a single top-level folder (our exports do that).
    const QString target = Paths::instanceDir(folderName);
    if (!FS::extractZip(zipPath, target, &result.error)) {
        return result;
    }
    // If the content landed under one top-level folder, move it up.
    const auto top = FS::listDirectory(target, {}, true, false);
    if (top.size() == 1 && !FS::isFile(target + QStringLiteral("/instance.json"))) {
        const QString inner = target + u'/' + top.first().name;
        if (FS::isFile(inner + QStringLiteral("/instance.json"))) {
            const auto innerEntries = FS::listDirectory(inner, {}, true, true);
            for (const auto& e : innerEntries) {
                FS::moveFile(e.path, target + u'/' + e.name);
            }
            FS::removeDirectoryRecursive(inner);
        }
    }
    Minecraft::Instance inst(target);
    if (!inst.isValid()) {
        result.error = QStringLiteral("Bundle has no valid instance.json");
        return result;
    }
    result.ok = true;
    result.folderName = folderName;
    result.displayName = inst.name();
    result.mcVersion = inst.id();
    OBLOG_INFO("import", QStringLiteral("Imported native bundle %1").arg(folderName));
    return result;
}

ImportResult PackImport::importFolder(const QString& dirPath, const QString& folderName) {
    ImportResult result;
    if (!FS::copyDirectoryRecursive(dirPath, Paths::instanceDir(folderName), &result.error)) {
        return result;
    }
    Minecraft::Instance inst(Paths::instanceDir(folderName));
    if (!inst.isValid()) {
        // Write a minimal instance.json guessing the version from patch files.
        result.warnings << QStringLiteral("Folder has no instance metadata; set the "
                                          "Minecraft version in the instance editor.");
    }
    result.ok = true;
    result.folderName = folderName;
    result.displayName = inst.isValid() ? inst.name() : folderName;
    result.mcVersion = inst.isValid() ? inst.id() : QString();
    return result;
}

ImportResult PackImport::importFromZip(const QString& zipPath, const QString& folderName) {
    if (!FS::isFile(zipPath)) {
        ImportResult r;
        r.error = QStringLiteral("No such file: %1").arg(zipPath);
        return r;
    }
    if (isModrinthPack(zipPath)) return importModrinth(zipPath, folderName);
    if (isCurseForgePack(zipPath)) return importCurseForge(zipPath, folderName);
    if (isMultiMcPack(zipPath)) return importMultiMc(zipPath, folderName);
    if (isTechnicPack(zipPath)) return importTechnic(zipPath, folderName);
    if (isNativeBundle(zipPath)) return importNative(zipPath, folderName);
    // Unknown zip: try MMC-style then fall back to native-ish extraction.
    ImportResult r;
    r.error = QStringLiteral("Unrecognized pack format (expected mrpack/CF manifest/"
                             "mmc-pack.json/pack.json/instance.json)");
    return r;
}

ImportResult PackImport::importFromFolder(const QString& dirPath, const QString& folderName) {
    return importFolder(dirPath, folderName);
}

}  // namespace OpenBlock::ModPlatform
