// modplatform/LoaderMeta.h — loader version metadata: Fabric, Quilt, Forge,
// NeoForge, LiteLoader. Fetches loader version lists and produces component
// patches (version-JSON shaped) for an instance.
#pragma once

#include "../minecraft/VersionFile.h"

#include <QString>
#include <QStringList>
#include <functional>

namespace OpenBlock::ModPlatform {

struct LoaderVersion {
    QString version;
    bool stable = true;
};

class LoaderMeta {
   public:
    // ---- Fabric / Quilt (meta API returns complete profile JSONs) -------------
    /// Installed loader versions (newest first).
    static QList<LoaderVersion> fabricVersions(bool allowNetwork = true);
    static QList<LoaderVersion> quiltVersions(bool allowNetwork = true);
    /// Minecraft versions supported by the loader meta.
    static QStringList fabricMcVersions(bool allowNetwork = true);

    /// Build the component patch for a Fabric install: fetches
    /// https://meta.fabricmc.net/v2/versions/loader/<mc>/<loader>/profile/json
    /// which is a version-JSON with inheritsFrom=<mc>.
    static bool fabricPatch(const QString& mcVersion, const QString& loaderVersion,
                            QByteArray* patchJsonOut, QString* error = nullptr);
    static bool quiltPatch(const QString& mcVersion, const QString& loaderVersion,
                           QByteArray* patchJsonOut, QString* error = nullptr);

    // ---- Forge / NeoForge -----------------------------------------------------
    /// Forge promotions (recommended/latest per MC version).
    struct ForgePromotions {
        QString recommended;
        QString latest;
    };
    static bool forgePromotions(const QString& mcVersion, ForgePromotions* out,
                                QString* error = nullptr);
    /// Forge versions list for a MC version.
    static QStringList forgeVersions(const QString& mcVersion, bool allowNetwork = true);
    /// NeoForge versions list for a MC version.
    static QStringList neoForgeVersions(const QString& mcVersion, bool allowNetwork = true);
    /// Installer download URLs.
    static QString forgeInstallerUrl(const QString& mcVersion, const QString& forgeVersion);
    static QString neoForgeInstallerUrl(const QString& mcVersion, const QString& neoVersion);
    /// NeoForge: the maven metadata exposes a client version.json we can use as a
    /// patch (modern NeoForge supports the same scheme Forge uses post-1.13).
    static bool neoForgePatch(const QString& mcVersion, const QString& neoVersion,
                              QByteArray* patchJsonOut, QString* error = nullptr);

    // ---- LiteLoader -----------------------------------------------------------
    static bool liteLoaderPatch(const QString& mcVersion, QString* error = nullptr);

    /// Generic blocking JSON GET through the NetJob cache (used by all of the above).
    static QByteArray cachedGet(const QString& url, QString* error = nullptr);
};

}  // namespace OpenBlock::ModPlatform
