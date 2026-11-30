// modplatform/PackImport.h — modpack/instance import: Modrinth (.mrpack),
// CurseForge (manifest.json), MultiMC/Prism (mmc-pack.json), Technic, FTB,
// ATLauncher, and native OpenBlock bundles.
#pragma once

#include "../minecraft/Instance.h"

#include <QString>
#include <QStringList>

class QJsonObject;

namespace OpenBlock::ModPlatform {

struct ImportResult {
    bool ok = false;
    QString folderName;      // created instance folder
    QString displayName;
    QString mcVersion;
    QString loaderDescription;   // "Fabric 0.15.6", "Forge 49.0.30", ...
    QStringList warnings;
    QString error;
    // Files to download after import (url, dest, sha1) — from manifest-style packs.
    struct PendingDownload {
        QString url;
        QString destPath;
        QString sha1;
        qint64 size = 0;
    };
    QList<PendingDownload> pendingDownloads;
};

class PackImport {
   public:
    /// Auto-detect the pack type from a zip/folder and import it.
    /// `folderName` is the target instance folder (chosen by the caller/UI).
    static ImportResult importFromZip(const QString& zipPath, const QString& folderName);
    static ImportResult importFromFolder(const QString& dirPath, const QString& folderName);

    /// Format probes (public for tests).
    static bool isModrinthPack(const QString& zipPath);
    static bool isCurseForgePack(const QString& zipPath);
    static bool isMultiMcPack(const QString& zipPath);
    static bool isTechnicPack(const QString& zipPath);
    static bool isNativeBundle(const QString& zipPath);

   private:
    static ImportResult importModrinth(const QString& zipPath, const QString& folderName);
    static ImportResult importCurseForge(const QString& zipPath, const QString& folderName);
    static ImportResult importMultiMc(const QString& zipPath, const QString& folderName);
    static ImportResult importTechnic(const QString& zipPath, const QString& folderName);
    static ImportResult importNative(const QString& zipPath, const QString& folderName);
    static ImportResult importFolder(const QString& dirPath, const QString& folderName);
    /// Create the instance skeleton and finalize the ImportResult.
    static ImportResult finishImport(const QString& folderName, const QString& displayName,
                                     const QString& mcVersion,
                                     const QList<QByteArray>& patchJsons,
                                     const QStringList& patchUids,
                                     const QStringList& patchVersions,
                                     ImportResult result);
};

}  // namespace OpenBlock::ModPlatform
