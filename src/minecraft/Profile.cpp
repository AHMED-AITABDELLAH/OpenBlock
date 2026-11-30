// minecraft/Profile.cpp
#include "Profile.h"

namespace OpenBlock::Minecraft {

QList<Library> ResolvedProfile::applicableLibraries(const RuleContext& ctx) const {
    QList<Library> out;
    for (const Library& lib : libraries) {
        if (lib.applies(ctx)) out.push_back(lib);
    }
    return out;
}

QStringList ResolvedProfile::classpath(const QString& librariesDir,
                                       const QString& clientJarPath,
                                       const RuleContext& ctx) const {
    QStringList out;
    out << clientJarPath;
    for (const Library& lib : applicableLibraries(ctx)) {
        const QString path = librariesDir + u'/' + lib.storagePath();
        if (!out.contains(path)) out << path;
    }
    return out;
}

ResolvedProfile MinecraftProfile::resolve(const VersionFile& base,
                                          const QList<VersionFile>& orderedPatches,
                                          QStringList* warnings) {
    ResolvedProfile out;
    VersionFile merged = base;

    for (const VersionFile& patch : orderedPatches) {
        if (patch.id.isEmpty() && patch.libraries.isEmpty() && patch.gameArgs.isEmpty() &&
            patch.jvmArgs.isEmpty() && patch.mainClass.isEmpty()) {
            if (warnings) *warnings << QStringLiteral("Skipping empty/invalid patch");
            continue;
        }
        merged.applyPatch(patch);
    }

    out.id = merged.id;
    out.mainClass = merged.mainClass;
    out.jarFileId = merged.jarOverride.isEmpty() ? merged.id : merged.jarOverride;
    out.assetsId = merged.assetIndex.valid() ? merged.assetIndex.id : merged.assetsId;
    out.assetIndex = merged.assetIndex;
    out.libraries = merged.libraries;
    out.javaMajor = merged.javaMajor;
    out.clientDownload = merged.clientDownload;
    out.loggingArgument = merged.loggingArgument;
    out.loggingFileId = merged.loggingFileId;
    out.loggingFile = merged.loggingFile;
    out.minecraftArguments = merged.minecraftArguments;
    out.tweakers = merged.tweakers;

    // Keep structured args (rules are evaluated at build time — the rule context
    // depends on launch features like demo mode and quick play).
    out.gameArgs = merged.gameArgs;
    out.jvmArgs = merged.jvmArgs;
    if (out.mainClass.isEmpty() && warnings)
        *warnings << QStringLiteral("Resolved profile has no mainClass");

    return out;
}

}  // namespace OpenBlock::Minecraft
