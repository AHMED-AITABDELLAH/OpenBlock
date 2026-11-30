// minecraft/Instance.h — instance model: folder layout, per-instance settings,
// component patches, resolved profile, play-time tracking.
#pragma once

#include "../core/Paths.h"
#include "../core/Settings.h"
#include "../minecraft/Profile.h"
#include "../minecraft/Rule.h"
#include "../minecraft/VersionFile.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace OpenBlock::Minecraft {

/// Global settings store for per-instance override fallbacks (set at app startup).
Settings* AppSettings();
void SetAppSettings(Settings* s);

QString FS_nameOf(const QString& path);  // small helper (wraps QFileInfo)

/// One instance = one folder under instances/. Layout (Prism-compatible folders):
///   .minecraft/ (minecraft/ in the launcher root naming — we use "minecraft"),
///   mods/, config/, saves/, resourcepacks/, shaderpacks/, screenshots/, logs/,
///   natives/, openblock-pack.json (components), instance.json (metadata),
///   mmc-pack.json read for MultiMC/Prism imports.
class Instance {
   public:
    explicit Instance(const QString& folderPath);
    Instance(Instance&&) = default;             // movable (unique_ptr settings)
    Instance& operator=(Instance&&) = default;
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    // ---- identity / metadata -------------------------------------------------
    QJsonObject metadata() const { return m_metadata; }
    void updateMetadata(const QJsonObject& meta) {
        m_metadata = meta;
        saveMetadata();
    }
    QString folderPath() const { return m_folderPath; }
    QString folderName() const { return FS_nameOf(m_folderPath); }
    bool isValid() const { return m_valid; }
    QString id() const { return m_metadata.value(u"id").toString(); }  // minecraft version
    QString name() const;
    void setName(const QString& name);
    QString group() const;
    void setGroup(const QString& group);
    QStringList tags() const;
    void setTags(const QStringList& tags);
    QString notes() const;
    void setNotes(const QString& notes);
    QString iconKey() const;
    void setIconKey(const QString& key);
    QDateTime lastPlayed() const;
    qint64 totalPlayTimeSeconds() const;
    void addPlayTime(qint64 seconds);
    void setLastPlayed(const QDateTime& t);

    // ---- settings (child store over global) -----------------------------------
    Settings* settings() const { return m_settings.get(); }

    // ---- folders ---------------------------------------------------------------
    QString minecraftDir() const { return m_folderPath + QStringLiteral("/minecraft"); }
    QString modsDir() const { return m_folderPath + QStringLiteral("/minecraft/mods"); }
    QString configDir() const { return m_folderPath + QStringLiteral("/minecraft/config"); }
    QString savesDir() const { return m_folderPath + QStringLiteral("/minecraft/saves"); }
    QString resourcePacksDir() const {
        return m_folderPath + QStringLiteral("/minecraft/resourcepacks");
    }
    QString shaderPacksDir() const {
        return m_folderPath + QStringLiteral("/minecraft/shaderpacks");
    }
    QString screenshotsDir() const { return m_folderPath + QStringLiteral("/screenshots"); }
    QString logsDir() const { return m_folderPath + QStringLiteral("/logs"); }
    QString nativesDir() const { return m_folderPath + QStringLiteral("/natives"); }
    QString clientJarPath() const { return m_folderPath + QStringLiteral("/minecraft/client.jar"); }

    // ---- components (patch chain) ----------------------------------------------
    /// Components are stored as openblock-pack.json: {"components":[{"uid","version","cachedVersioJSON"...}]}
    QList<VersionFile> componentPatches(QStringList* warnings = nullptr) const;
    /// Components are stored with their raw version JSONs (so custom JSON survives).
    void setComponentPatches(const QStringList& uids, const QStringList& versions,
                             const QList<QByteArray>& patchJsons);
    QStringList componentUids() const;
    QStringList componentVersions() const;

    /// Resolve the full profile: fetches the base Mojang JSON from cache (must exist),
    /// applies patches. Returns nullopt with reason when impossible.
    std::optional<ResolvedProfile> resolveProfile(QStringList* warnings = nullptr,
                                                  QString* error = nullptr) const;

    // ---- lifecycle ---------------------------------------------------------------
    bool saveMetadata(QString* error = nullptr);
    static Instance createNew(const QString& folderName, const QString& mcVersionId,
                              const QString& displayName, QString* error = nullptr);
    static bool removeInstance(const QString& folderPath, bool trash = true);
    static bool copyInstance(const QString& from, const QString& toFolderName,
                             QString* error = nullptr);
    static bool renameInstance(const QString& from, const QString& toFolderName,
                               QString* error = nullptr);

    /// Ensure the folder layout exists.
    bool ensureFolders(QString* error = nullptr);

   private:
    QString m_folderPath;
    bool m_valid = false;
    bool m_dirty = false;
    QJsonObject m_metadata;  // instance.json
    std::unique_ptr<Settings> m_settings;
};

}  // namespace OpenBlock::Minecraft
