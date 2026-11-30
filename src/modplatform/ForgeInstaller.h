// modplatform/ForgeInstaller.h — Forge/NeoForge installer processing:
// runs the installer's processors natively (no installer GUI), assembles the
// component patch and binpatches the client jar.
#pragma once

#include "../minecraft/Profile.h"

#include <QJsonObject>
#include <QString>
#include <functional>

namespace OpenBlock::ModPlatform {

/// Implements the Forge/NeoForge "install_profile" processing chain:
///   installer.jar -> install_profile.json { libraries, processors, data }
///   processors: java -cp <libs> <main> <args...> with {DATA} substitution
///   outputs: expected file -> hash (verified after each processor)
class ForgeInstaller {
   public:
    enum class Result {
        Success,
        DownloadFailed,
        BadInstaller,
        ProcessorFailed,
        VerificationFailed,
        Unsupported
    };

    struct Options {
        QString javaPath;             // JVM used to run processors
        QString mcVersion;            // e.g. "1.20.4"
        QString forgeVersion;         // full id, e.g. "1.20.4-forge-49.0.30"
        QString librariesDir;         // shared library store
        QString minecraftDir;         // instance .minecraft (client jar lives here)
        QString clientJarPath;
        QString cacheDir;             // work dir for installer payloads
        bool offline = false;         // fail instead of downloading
    };

    /// Progress callback: (step description, 0..1 or -1 indeterminate).
    using ProgressFn = std::function<void(const QString&, double)>;

    /// Full install: download installer -> parse -> run processors -> produce patch.
    /// Returns the component patch (version-JSON shaped) on success.
    static Result install(const Options& options, QByteArray* patchJsonOut,
                          QString* errorOut = nullptr, ProgressFn progress = nullptr);

    /// Run only the processors of an already-extracted install_profile.json
    /// (exposed for tests with a synthetic profile).
    static Result runProcessors(const QJsonObject& installProfile, const Options& options,
                                QString* errorOut = nullptr, ProgressFn progress = nullptr);

    /// Substitute {DATA} tokens in a processor argument string.
    static QString substituteData(const QString& arg, const QJsonObject& data,
                                  const Options& options, const QJsonObject& dataMap);
};

}  // namespace OpenBlock::ModPlatform
