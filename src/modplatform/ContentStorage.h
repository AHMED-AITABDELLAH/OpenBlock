// modplatform/ContentStorage.h — instance content: mods metadata, worlds (NBT
// level.dat summaries + backups), resource/shader packs, screenshots, servers.dat.
#pragma once

#include "../nbt/NBT.h"

#include <QDateTime>
#include <QString>
#include <QStringList>

class QJsonObject;

namespace OpenBlock::Content {

// ---- mods ------------------------------------------------------------------
struct ModInfo {
    QString fileName;      // mod jar file name
    QString modId;
    QString name;
    QString version;
    QString loader;        // fabric / quilt / forge / unknown
    QStringList dependencies;   // mod ids
    QStringList supportedVersions;
    QString iconPath;      // extracted icon (empty if none)
    bool enabled = true;
};

class Mods {
   public:
    /// Scan a mods directory; parses fabric.mod.json / quilt.mod.json /
    /// META-INF/mods.toml / mcmod.info from the jars.
    static QList<ModInfo> scan(const QString& modsDir);
    /// Parse a single mod jar.
    static ModInfo parseModJar(const QString& jarPath);
    /// Enable/disable by renaming .jar <-> .jar.disabled.
    static bool setEnabled(const QString& jarPath, bool enabled);
    static bool isEnabled(const QString& jarPath);
};

// ---- worlds ------------------------------------------------------------------
struct WorldInfo {
    QString folderName;
    QString levelName;
    QDateTime lastPlayed;
    int gameMode = 0;       // 0 survival, 1 creative, 2 adventure
    QString version;        // e.g. "1.20.4" (Version/Name in level.dat)
    qint64 sizeBytes = 0;
};

class Worlds {
   public:
    static QList<WorldInfo> scan(const QString& savesDir);
    static WorldInfo parseWorld(const QString& worldDir);
    /// Backup a world to a zip under `backupDir`; returns the zip path.
    static QString backup(const QString& worldDir, const QString& backupDir,
                          QString* error = nullptr);
    /// Restore a backup zip into `savesDir`.
    static bool restore(const QString& backupZip, const QString& savesDir,
                        QString* error = nullptr);
    static bool remove(const QString& worldDir);
    static bool copyWorld(const QString& worldDir, const QString& savesDir,
                          QString* error = nullptr);
};

// ---- servers -----------------------------------------------------------------
struct ServerEntry {
    QString name;
    QString address;
    quint16 port = 25565;
    bool hidden = false;
    int index = 0;
};

class Servers {
   public:
    /// Parse servers.dat from an instance minecraft dir.
    static QList<ServerEntry> read(const QString& minecraftDir);
    /// Append/replace an entry ("join on launch" quick-add) and save.
    static bool addOrUpdate(const QString& minecraftDir, const ServerEntry& entry,
                            QString* error = nullptr);
};

// ---- screenshots / packs ------------------------------------------------------
class Screenshots {
   public:
    struct Entry {
        QString path;
        QString fileName;
        QDateTime taken;
        qint64 sizeBytes = 0;
    };
    static QList<Entry> scan(const QString& screenshotsDir);
};

struct PackInfo {
    QString path;
    QString fileName;
    QString description;  // pack.mcmeta description when available
};

class Packs {
   public:
    static QList<PackInfo> scanResourcePacks(const QString& resourcePacksDir);
    static QList<PackInfo> scanShaderPacks(const QString& shaderPacksDir);
};

}  // namespace OpenBlock::Content
