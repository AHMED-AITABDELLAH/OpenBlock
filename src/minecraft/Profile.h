// minecraft/Profile.h — profile composition: base version + ordered component patches.
#pragma once

#include "../minecraft/VersionFile.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace OpenBlock::Minecraft {

/// The fully-resolved launch profile for an instance: everything needed to build
/// the command line and the download plan.
struct ResolvedProfile {
    QString id;
    QString mainClass;
    QString jarFileId;      // which version's client jar to use (empty = own id)
    QString assetsId;       // resolved asset index id
    AssetIndexRef assetIndex;
    QList<Library> libraries;          // merged, deduped
    QList<Arg> jvmArgs;                // structured, rules intact (evaluated at build)
    QList<Arg> gameArgs;               // structured, rules intact
    QString minecraftArguments;        // legacy (pre-1.13) game args string
    int javaMajor = 0;
    DownloadInfo clientDownload;
    QString loggingArgument;
    QString loggingFileId;
    DownloadInfo loggingFile;
    QStringList tweakers;

    /// Libraries that apply in the given context (rules evaluated).
    QList<Library> applicableLibraries(const RuleContext& ctx) const;
    /// Full classpath (ordered: vanilla-first, patches after).
    QStringList classpath(const QString& librariesDir, const QString& clientJarPath,
                          const RuleContext& ctx) const;
};

/// Compose a base (Mojang) version file with an ordered list of patches.
/// Patches are applied in order; the LAST patch wins for scalars.
class MinecraftProfile {
   public:
    /// Resolve a chain: base file (from Mojang) + patches (components). Never fails
    /// hard: a malformed patch is skipped (reported through `warnings`).
    static ResolvedProfile resolve(const VersionFile& base,
                                   const QList<VersionFile>& orderedPatches,
                                   QStringList* warnings = nullptr);
};

}  // namespace OpenBlock::Minecraft
