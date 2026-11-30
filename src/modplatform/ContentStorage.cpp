// modplatform/ContentStorage.cpp
#include "ContentStorage.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QRegularExpression>

namespace OpenBlock::Content {

// ------------------------------------------------------------------- mods ---
ModInfo Mods::parseModJar(const QString& jarPath) {
    ModInfo info;
    info.fileName = FS::fileNameOf(jarPath);
    info.enabled = isEnabled(jarPath);

    // fabric.mod.json (Fabric & Quilt derive from it too).
    bool ok = false;
    const QByteArray fabricJson =
        FS::readZipEntry(jarPath, QStringLiteral("fabric.mod.json"), &ok);
    if (ok && !fabricJson.isEmpty()) {
        const QJsonObject obj = Json::parseObject(fabricJson);
        if (!obj.isEmpty()) {
            info.loader = Json::has(obj, "quilt_loader") ? QStringLiteral("quilt")
                                                         : QStringLiteral("fabric");
            // Fabric: {"id", "version", "name", "depends": {...}}
            info.modId = Json::getString(obj, "id");
            info.version = Json::getString(obj, "version");
            info.name = Json::getString(obj, "name", info.modId);
            const QJsonObject depends = Json::getObject(obj, "depends");
            for (auto it = depends.begin(); it != depends.end(); ++it)
                info.dependencies << it.key();
            // Icon inside the jar.
            const QString icon = Json::getString(obj, "icon");
            if (!icon.isEmpty()) {
                const QString iconTarget =
                    QDir::tempPath() + QStringLiteral("/openblock-modicon-%1-%2")
                                          .arg(QCoreApplication::applicationPid())
                                          .arg(qHash(jarPath + icon));
                if (FS::extractZipEntry(jarPath, icon, iconTarget)) {
                    info.iconPath = iconTarget;
                }
            }
            return info;
        }
    }
    // META-INF/mods.toml (Forge 1.13+).
    const QByteArray toml = FS::readZipEntry(jarPath, QStringLiteral("META-INF/mods.toml"), &ok);
    if (ok && !toml.isEmpty()) {
        info.loader = QStringLiteral("forge");
        const QString text = QString::fromUtf8(toml);
        // Minimal TOML scan of the [[mods]] table: modId, version, displayName.
        static const QRegularExpression modIdRe(QStringLiteral("modId\\s*=\\s*\"([^\"]+)\""));
        static const QRegularExpression versionRe(QStringLiteral("version\\s*=\\s*\"([^\"]+)\""));
        static const QRegularExpression nameRe(QStringLiteral("displayName\\s*=\\s*\"([^\"]+)\""));
        const QRegularExpressionMatch m1 = modIdRe.match(text);
        const QRegularExpressionMatch m2 = versionRe.match(text);
        const QRegularExpressionMatch m3 = nameRe.match(text);
        if (m1.hasMatch()) info.modId = m1.captured(1);
        if (m2.hasMatch()) info.version = m2.captured(1);
        if (m3.hasMatch()) info.name = m3.captured(1);
        return info;
    }
    // mcmod.info (legacy Forge).
    const QByteArray legacy = FS::readZipEntry(jarPath, QStringLiteral("mcmod.info"), &ok);
    if (ok && !legacy.isEmpty()) {
        info.loader = QStringLiteral("forge-legacy");
        const QJsonDocument doc = Json::parseDocument(legacy);
        const QJsonArray mods = doc.object().value(u"modList").toArray();
        if (!mods.isEmpty()) {
            const QJsonObject m = mods.first().toObject();
            info.modId = Json::getString(m, "modid");
            info.version = Json::getString(m, "version");
            info.name = Json::getString(m, "name", info.modId);
        }
        return info;
    }
    return info;
}

QList<ModInfo> Mods::scan(const QString& modsDir) {
    QList<ModInfo> out;
    const auto entries =
        FS::listDirectory(modsDir, {QStringLiteral("*.jar"), QStringLiteral("*.jar.disabled")});
    for (const auto& e : entries) {
        if (!e.path.endsWith(QStringLiteral(".jar")) &&
            !e.path.endsWith(QStringLiteral(".jar.disabled")))
            continue;
        out.push_back(parseModJar(e.path));
    }
    return out;
}

bool Mods::isEnabled(const QString& jarPath) {
    return !jarPath.endsWith(QStringLiteral(".disabled"));
}

bool Mods::setEnabled(const QString& jarPath, bool enabled) {
    const QString target =
        enabled ? (jarPath.endsWith(QStringLiteral(".jar.disabled"))
                      ? jarPath.left(jarPath.size() - QStringLiteral(".disabled").size())
                      : jarPath)
                : (jarPath.endsWith(QStringLiteral(".disabled"))
                       ? jarPath
                       : jarPath + QStringLiteral(".disabled"));
    return FS::moveFile(jarPath, target);
}

// ----------------------------------------------------------------- worlds ---
WorldInfo Worlds::parseWorld(const QString& worldDir) {
    WorldInfo info;
    info.folderName = FS::fileNameOf(worldDir);
    info.sizeBytes = FS::directorySize(worldDir);
    const QByteArray levelDat = FS::readBinaryFile(worldDir + QStringLiteral("/level.dat"));
    if (!levelDat.isEmpty()) {
        const NBT::TagPtr root = NBT::Reader::parseGzip(levelDat);
        if (root) {
            const NBT::TagPtr data = root->child(QStringLiteral("Data"));
            if (data) {
                info.levelName = data->child(QStringLiteral("LevelName"))
                                     ? data->child(QStringLiteral("LevelName"))->asString()
                                     : info.folderName;
                if (const NBT::TagPtr lp = data->child(QStringLiteral("LastPlayed")))
                    info.lastPlayed = QDateTime::fromMSecsSinceEpoch(lp->asLong());
                if (const NBT::TagPtr gm = data->child(QStringLiteral("GameType")))
                    info.gameMode = int(gm->asLong());
                const NBT::TagPtr version = data->child(QStringLiteral("Version"));
                if (version) {
                    if (const NBT::TagPtr vn = version->child(QStringLiteral("Name")))
                        info.version = vn->asString();
                }
            }
        }
    }
    if (info.levelName.isEmpty()) info.levelName = info.folderName;
    return info;
}

QList<WorldInfo> Worlds::scan(const QString& savesDir) {
    QList<WorldInfo> out;
    for (const auto& e : FS::listDirectory(savesDir, {}, true, false)) {
        if (FS::isFile(e.path + QStringLiteral("/level.dat"))) {
            out.push_back(parseWorld(e.path));
        }
    }
    return out;
}

QString Worlds::backup(const QString& worldDir, const QString& backupDir, QString* error) {
    if (!FS::ensureDirectoryExists(backupDir, error)) return {};
    const QString stamp =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss"));
    const QString zip = backupDir + u'/' + FS::fileNameOf(worldDir) + u'-' + stamp +
                        QStringLiteral(".zip");
    if (!FS::createZipFromDir(worldDir, zip, error, FS::fileNameOf(worldDir))) return {};
    return zip;
}

bool Worlds::restore(const QString& backupZip, const QString& savesDir, QString* error) {
    return FS::extractZip(backupZip, savesDir, error);
}

bool Worlds::remove(const QString& worldDir) { return FS::trashOrDelete(worldDir); }

bool Worlds::copyWorld(const QString& worldDir, const QString& savesDir, QString* error) {
    const QString target = savesDir + u'/' + FS::fileNameOf(worldDir) +
                           QStringLiteral(" (copy)");
    return FS::copyDirectoryRecursive(worldDir, target);
}

// ---------------------------------------------------------------- servers ---
QList<ServerEntry> Servers::read(const QString& minecraftDir) {
    QList<ServerEntry> out;
    const QByteArray bytes = FS::readBinaryFile(minecraftDir + QStringLiteral("/servers.dat"));
    if (bytes.isEmpty()) return out;
    const NBT::TagPtr root = NBT::Reader::parseGzip(bytes);
    if (!root) return out;
    const NBT::TagPtr servers = root->child(QStringLiteral("servers"));
    if (!servers || !servers->isList()) return out;
    int index = 0;
    for (const NBT::TagPtr& entry : servers->list) {
        ServerEntry e;
        e.index = index++;
        if (const NBT::TagPtr n = entry->child(QStringLiteral("name")))
            e.name = n->asString();
        if (const NBT::TagPtr ipTag = entry->child(QStringLiteral("ip"))) {
            const QString ip = ipTag->asString();
            const int colon = ip.lastIndexOf(u':');
            if (colon > 0) {
                e.address = ip.left(colon);
                e.port = quint16(ip.mid(colon + 1).toInt());
            } else {
                e.address = ip;
            }
        }
        if (const NBT::TagPtr h = entry->child(QStringLiteral("hidden")))
            e.hidden = h->asLong() != 0;
        out.push_back(e);
    }
    return out;
}

bool Servers::addOrUpdate(const QString& minecraftDir, const ServerEntry& entry,
                          QString* error) {
    const QString path = minecraftDir + QStringLiteral("/servers.dat");
    const QByteArray bytes = FS::readBinaryFile(path);
    NBT::TagPtr serversTag;
    if (!bytes.isEmpty()) {
        if (const NBT::TagPtr root = NBT::Reader::parseGzip(bytes)) {
            serversTag = root->child(QStringLiteral("servers"));
        }
    }
    if (!serversTag || !serversTag->isList()) {
        serversTag = NBT::TagPtr::create();
        serversTag->type = NBT::TagType::List;
        serversTag->listElementType = NBT::TagType::Compound;
    }
    // Build the new compound entry.
    auto compound = NBT::Writer::makeCompound();
    compound->name = QStringLiteral("entry");
    compound->compound.insert(QStringLiteral("name"), NBT::Writer::str(entry.name));
    compound->compound.insert(
        QStringLiteral("ip"),
        NBT::Writer::str(entry.address + (entry.port == 25565 ? QString()
                                                              : QStringLiteral(":%1").arg(entry.port))));
    compound->compound.insert(QStringLiteral("hidden"), NBT::Writer::integer(entry.hidden ? 1 : 0));
    // Replace same-address entry or append.
    bool replaced = false;
    for (int i = 0; i < serversTag->list.size(); ++i) {
        const NBT::TagPtr ipTag = serversTag->list[i]->child(QStringLiteral("ip"));
        const QString ip = ipTag ? ipTag->asString() : QString();
        if (ip == entry.address || ip.startsWith(entry.address + u':')) {
            serversTag->list[i] = compound;
            replaced = true;
            break;
        }
    }
    if (!replaced) serversTag->list.push_back(compound);

    auto root = NBT::Writer::makeCompound();
    root->compound.insert(QStringLiteral("servers"), serversTag);
    return FS::atomicWrite(path, NBT::Writer::writeGzip(QStringLiteral(""), root), error);
}

// ------------------------------------------------------- screenshots/packs ---
QList<Screenshots::Entry> Screenshots::scan(const QString& screenshotsDir) {
    QList<Entry> out;
    for (const auto& e :
         FS::listDirectory(screenshotsDir, {QStringLiteral("*.png")}, false, true)) {
        Entry s;
        s.path = e.path;
        s.fileName = e.name;
        s.taken = e.mtime;
        s.sizeBytes = e.size;
        out.push_back(s);
    }
    return out;
}

QList<PackInfo> Packs::scanResourcePacks(const QString& dir) {
    QList<PackInfo> out;
    for (const auto& e : FS::listDirectory(dir, {QStringLiteral("*.zip")}, false, true)) {
        PackInfo p;
        p.path = e.path;
        p.fileName = e.name;
        bool ok = false;
        const QByteArray meta = FS::readZipEntry(e.path, QStringLiteral("pack.mcmeta"), &ok);
        if (ok) {
            const QJsonObject obj = Json::parseObject(meta);
            p.description = Json::getString(Json::getObject(obj, "pack"), "description");
        }
        out.push_back(p);
    }
    // Folder-based packs too.
    for (const auto& e : FS::listDirectory(dir, {}, true, false)) {
        if (FS::isFile(e.path + QStringLiteral("/pack.mcmeta"))) {
            PackInfo p;
            p.path = e.path;
            p.fileName = e.name;
            const QJsonObject obj =
                Json::parseObject(FS::readBinaryFile(e.path + QStringLiteral("/pack.mcmeta")));
            p.description = Json::getString(Json::getObject(obj, "pack"), "description");
            out.push_back(p);
        }
    }
    return out;
}

QList<PackInfo> Packs::scanShaderPacks(const QString& dir) {
    // Shaderpacks are plain zips (with shaders/ inside); reuse resource pack scan.
    QList<PackInfo> out;
    for (const auto& e : FS::listDirectory(dir, {QStringLiteral("*.zip")}, false, true)) {
        PackInfo p;
        p.path = e.path;
        p.fileName = e.name;
        const QStringList entries = FS::listZipEntries(e.path);
        p.description = entries.contains(QStringLiteral("shaders/"))
                            ? QStringLiteral("shader pack")
                            : QString();
        out.push_back(p);
    }
    return out;
}

}  // namespace OpenBlock::Content
