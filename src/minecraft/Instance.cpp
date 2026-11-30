// minecraft/Instance.cpp
#include "Instance.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Logging.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>

namespace OpenBlock::Minecraft {

QString FS_nameOf(const QString& path) { return QFileInfo(path).fileName(); }

Instance::Instance(const QString& folderPath) : m_folderPath(folderPath) {
    const QString metaFile = m_folderPath + QStringLiteral("/instance.json");
    if (!FS::isFile(metaFile)) {
        m_valid = false;
        return;
    }
    m_metadata = Json::parseObject(FS::readBinaryFile(metaFile));
    m_valid = !m_metadata.isEmpty();
    m_settings = std::make_unique<Settings>(m_folderPath + QStringLiteral("/instance-settings.json"),
                                            AppSettings(), nullptr);
    m_settings->load();
}

namespace {
Settings* g_globalSettings = nullptr;
}

Settings* AppSettings() { return g_globalSettings; }
void SetAppSettings(Settings* s) { g_globalSettings = s; }

QString Instance::name() const {
    const QString n = m_metadata.value(u"name").toString();
    return n.isEmpty() ? folderName() : n;
}

void Instance::setName(const QString& name) {
    m_metadata.insert(u"name", name);
    m_dirty = true;
}

QString Instance::group() const { return m_metadata.value(u"group").toString(); }
void Instance::setGroup(const QString& g) {
    m_metadata.insert(u"group", g);
    m_dirty = true;
}

QStringList Instance::tags() const {
    QStringList out;
    for (const QJsonValue& v : m_metadata.value(u"tags").toArray()) out << v.toString();
    return out;
}
void Instance::setTags(const QStringList& tags) {
    QJsonArray arr;
    for (const QString& t : tags) arr.append(t);
    m_metadata.insert(u"tags", arr);
    m_dirty = true;
}

QString Instance::notes() const { return m_metadata.value(u"notes").toString(); }
void Instance::setNotes(const QString& n) {
    m_metadata.insert(u"notes", n);
    m_dirty = true;
}

QString Instance::iconKey() const { return m_metadata.value(u"iconKey").toString(); }
void Instance::setIconKey(const QString& k) {
    m_metadata.insert(u"iconKey", k);
    m_dirty = true;
}

QDateTime Instance::lastPlayed() const {
    return QDateTime::fromSecsSinceEpoch(
        m_metadata.value(u"lastPlayed").toVariant().toLongLong());
}

qint64 Instance::totalPlayTimeSeconds() const {
    return m_metadata.value(u"totalPlayTimeSeconds").toVariant().toLongLong();
}

void Instance::addPlayTime(qint64 seconds) {
    m_metadata.insert(u"totalPlayTimeSeconds", totalPlayTimeSeconds() + seconds);
    m_metadata.insert(u"lastPlayed", QDateTime::currentSecsSinceEpoch());
    m_dirty = true;
}

void Instance::setLastPlayed(const QDateTime& t) {
    m_metadata.insert(u"lastPlayed", t.toSecsSinceEpoch());
    m_dirty = true;
}

QList<VersionFile> Instance::componentPatches(QStringList* warnings) const {
    QList<VersionFile> out;
    const QString packFile = m_folderPath + QStringLiteral("/openblock-pack.json");
    const QJsonObject pack = Json::parseObject(FS::readBinaryFile(packFile));
    const QJsonArray comps = Json::getArray(pack, "components");
    for (const QJsonValue& v : comps) {
        if (!v.isObject()) continue;
        const QJsonObject c = v.toObject();
        // The patch JSON is cached alongside the component.
        const QString patchFile =
            m_folderPath + QStringLiteral("/patches/") +
            Json::getString(c, "uid").replace(u'/', QStringLiteral("_")) + QStringLiteral(".json");
        const QByteArray bytes = FS::readBinaryFile(patchFile);
        QString err;
        const auto vf = VersionFile::parse(bytes, &err);
        if (vf.has_value()) {
            out.push_back(*vf);
        } else if (warnings) {
            *warnings << QStringLiteral("Component %1 unreadable: %2")
                             .arg(Json::getString(c, "uid"), err);
        }
    }
    return out;
}

void Instance::setComponentPatches(const QStringList& uids, const QStringList& versions,
                                   const QList<QByteArray>& patchJsons) {
    QJsonArray comps;
    for (int i = 0; i < uids.size(); ++i) {
        QJsonObject c;
        c.insert(u"uid", uids.value(i));
        c.insert(u"version", versions.value(i));
        // Persist the raw patch JSON next to the pack file.
        const QString patchFile = m_folderPath + QStringLiteral("/patches/") +
                                  uids.value(i).replace(u'/', QStringLiteral("_")) +
                                  QStringLiteral(".json");
        FS::ensureFilePathExists(patchFile);
        if (i < patchJsons.size() && !patchJsons[i].isEmpty()) {
            FS::atomicWrite(patchFile, patchJsons[i]);
        }
        comps.append(c);
    }
    QJsonObject pack;
    pack.insert(u"formatVersion", 1);
    pack.insert(u"components", comps);
    FS::atomicWrite(m_folderPath + QStringLiteral("/openblock-pack.json"),
                    QJsonDocument(pack).toJson(QJsonDocument::Indented));
    m_dirty = true;
}

QStringList Instance::componentUids() const {
    QStringList out;
    const QJsonObject pack =
        Json::parseObject(FS::readBinaryFile(m_folderPath + QStringLiteral("/openblock-pack.json")));
    for (const QJsonValue& v : Json::getArray(pack, "components"))
        out << v.toObject().value(u"uid").toString();
    return out;
}

QStringList Instance::componentVersions() const {
    QStringList out;
    const QJsonObject pack =
        Json::parseObject(FS::readBinaryFile(m_folderPath + QStringLiteral("/openblock-pack.json")));
    for (const QJsonValue& v : Json::getArray(pack, "components"))
        out << v.toObject().value(u"version").toString();
    return out;
}

std::optional<ResolvedProfile> Instance::resolveProfile(QStringList* warnings,
                                                        QString* error) const {
    const QString versionId = id();
    if (versionId.isEmpty()) {
        if (error) *error = QStringLiteral("Instance has no Minecraft version set");
        return std::nullopt;
    }
    // Base version JSON from the meta cache (downloaded by the manifest/version flow).
    const QString baseFile =
        Paths::metaCacheDir() + QStringLiteral("/versions/") + versionId + QStringLiteral(".json");
    const QByteArray baseBytes = FS::readBinaryFile(baseFile);
    if (baseBytes.isEmpty()) {
        if (error) *error = QStringLiteral("Version JSON for %1 is not cached").arg(versionId);
        return std::nullopt;
    }
    QString err;
    const auto base = VersionFile::parse(baseBytes, &err);
    if (!base.has_value()) {
        if (error) *error = QStringLiteral("Version JSON corrupt: %1").arg(err);
        return std::nullopt;
    }
    const QList<VersionFile> patches = componentPatches(warnings);
    return MinecraftProfile::resolve(*base, patches, warnings);
}

bool Instance::saveMetadata(QString* error) {
    m_metadata.insert(u"schemaVersion", 1);
    QJsonDocument doc(m_metadata);
    return FS::atomicWrite(m_folderPath + QStringLiteral("/instance.json"),
                           doc.toJson(QJsonDocument::Indented), error);
}

bool Instance::ensureFolders(QString* error) {
    bool ok = true;
    for (const QString& dir :
         {minecraftDir(), modsDir(), configDir(), savesDir(), resourcePacksDir(),
          shaderPacksDir(), screenshotsDir(), logsDir(), nativesDir(),
          m_folderPath + QStringLiteral("/patches")}) {
        if (!FS::ensureDirectoryExists(dir, error)) ok = false;
    }
    // settings file must exist so the Instance constructor validates
    if (!FS::isFile(m_folderPath + QStringLiteral("/instance-settings.json"))) {
        m_settings->save(error);
    }
    return ok;
}

Instance Instance::createNew(const QString& folderName, const QString& mcVersionId,
                             const QString& displayName, QString* error) {
    const QString path = Paths::instanceDir(folderName);
    if (FS::pathExists(path)) {
        if (error) *error = QStringLiteral("Instance folder already exists: %1").arg(folderName);
        return Instance(path);
    }
    Instance inst(path);
    inst.m_metadata = QJsonObject();
    inst.m_metadata.insert(u"id", mcVersionId);
    inst.m_metadata.insert(u"name", displayName.isEmpty() ? folderName : displayName);
    inst.m_metadata.insert(u"created", QDateTime::currentSecsSinceEpoch());
    inst.m_valid = true;
    inst.m_settings = std::make_unique<Settings>(path + QStringLiteral("/instance-settings.json"),
                                                 AppSettings(), nullptr);
    inst.m_settings->load();
    if (!inst.ensureFolders(error)) return inst;
    if (!inst.saveMetadata(error)) return inst;
    OBLOG_INFO("instances", QStringLiteral("Created instance %1 (%2)").arg(folderName, mcVersionId));
    return inst;
}

bool Instance::removeInstance(const QString& folderPath, bool trash) {
    if (!FS::isDirectory(folderPath)) return false;
    // Safety: only remove things under the instances dir.
    if (!folderPath.startsWith(Paths::instancesDir())) return false;
    return trash ? FS::trashOrDelete(folderPath) : FS::removeDirectoryRecursive(folderPath);
}

bool Instance::copyInstance(const QString& from, const QString& toFolderName, QString* error) {
    const QString to = Paths::instanceDir(toFolderName);
    if (FS::pathExists(to)) {
        if (error) *error = QStringLiteral("Target exists: %1").arg(toFolderName);
        return false;
    }
    return FS::copyDirectoryRecursive(from, to);
}

bool Instance::renameInstance(const QString& from, const QString& toFolderName, QString* error) {
    const QString to = Paths::instanceDir(toFolderName);
    if (FS::pathExists(to)) {
        if (error) *error = QStringLiteral("Target exists: %1").arg(toFolderName);
        return false;
    }
    return FS::moveFile(from, to);
}

}  // namespace OpenBlock::Minecraft
