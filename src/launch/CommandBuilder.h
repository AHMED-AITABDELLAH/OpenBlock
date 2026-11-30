// launch/CommandBuilder.h — builds the exact java command line for an instance.
// Pure function over (profile, instance settings, session, context) — fully testable
// without spawning anything.
#pragma once

#include "../accounts/Account.h"
#include "../minecraft/Profile.h"
#include "../minecraft/Rule.h"

#include <QString>
#include <QStringList>
#include <optional>

namespace OpenBlock::Launch {

/// Placeholder values substituted into profile args (${auth_player_name} etc.).
struct LaunchPlaceholders {
    QString authPlayerName;
    QString authUuid;
    QString authAccessToken;
    QString userType;
    QString versionName;
    QString versionType = QStringLiteral("release");  // release|snapshot|old_beta|...
    QString assetsIndexName;
    QString gameDirectory;
    QString assetsDirectory;
    QString clientJarOverride;  // instance's client.jar path
    QString authXuid = QStringLiteral("0");
    QString authSessionId = QStringLiteral("0");  // legacy
    QString clientId = QStringLiteral("0");
    // Feature toggles
    bool demoMode = false;
    bool customResolution = false;
    int resolutionWidth = 0;
    int resolutionHeight = 0;
    bool fullscreen = false;
    // Quick Play (1.20+)
    QString quickPlayWorld;       // singleplayer world folder name
    QString quickPlayServer;      // address
    QString quickPlayPort;        // server port
    QString quickPlayRealms;
    bool quickPlayEnabled() const {
        return !quickPlayWorld.isEmpty() || !quickPlayServer.isEmpty() ||
               !quickPlayRealms.isEmpty();
    }
};

/// JVM configuration from settings.
struct JvmOptions {
    QString javaPath;              // executable
    qint64 minMemoryMiB = 512;
    qint64 maxMemoryMiB = 2048;
    QStringList extraJvmArgs;      // user overrides (settings "minecraft/jvmArgs")
    QString wrapperCommand;        // e.g. "prime-run" / optirun (optional)
    QString permGenMiB;            // legacy -XX:PermSize (optional, empty = skip)
};

struct BuildResult {
    QStringList commandLine;  // full argv (wrapper + java + args + mainClass + game args)
    QString workingDirectory;
    QString nativesDir;
    QString logConfigArgument;
    QStringList classpath;
    QString error;  // non-empty on failure
    bool ok() const { return error.isEmpty(); }
};

class CommandBuilder {
   public:
    /// Build the complete command line.
    static BuildResult build(const Minecraft::ResolvedProfile& profile,
                             const JvmOptions& options, const LaunchPlaceholders& ph,
                             const QString& nativesDir, const QString& librariesDir,
                             const QString& logConfigPath);

    /// Substitute ${placeholders} in an arg string.
    static QString substitute(const QString& arg, const LaunchPlaceholders& ph);

    /// Evaluate a structured arg list: rules first, then placeholders; unknown
    /// placeholders drop the value (Prism behaviour).
    static QStringList evaluateArgs(const QList<Minecraft::Arg>& args,
                                    const Minecraft::RuleContext& ctx,
                                    const LaunchPlaceholders& ph);

    /// Game args including auth + window + quick play flags (modern versions).
    static QStringList gameArgs(const Minecraft::ResolvedProfile& profile,
                                const LaunchPlaceholders& ph,
                                const Minecraft::RuleContext& ctx);

    /// Auth arguments for the session type (offline / msa).
    static QStringList authArgs(const Accounts::AuthSession& session, bool legacyLayout);

    /// Quick Play JSON path support (1.20+ direct --quickPlayPath), returns the JSON
    /// content to write (empty when quick play is not used).
    static QByteArray quickPlayJson(const LaunchPlaceholders& ph);
};

}  // namespace OpenBlock::Launch
