// launch/CommandBuilder.cpp — builds the exact java command line.
#include "CommandBuilder.h"

#include "../core/FileSystem.h"
#include "AppConfig.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace OpenBlock::Launch {

using Minecraft::Arg;
using Minecraft::Library;
using Minecraft::Rule;
using Minecraft::ResolvedProfile;
using Minecraft::RuleContext;

QString CommandBuilder::substitute(const QString& arg, const LaunchPlaceholders& ph) {
    QString out = arg;
    const QHash<QString, QString> map = {
        {QStringLiteral("auth_player_name"), ph.authPlayerName},
        {QStringLiteral("auth_uuid"), ph.authUuid},
        {QStringLiteral("auth_access_token"), ph.authAccessToken},
        {QStringLiteral("auth_xuid"), ph.authXuid},
        {QStringLiteral("auth_session_id"), ph.authSessionId},
        {QStringLiteral("auth_client_id"), ph.clientId},
        {QStringLiteral("user_type"), ph.userType},
        {QStringLiteral("version_name"), ph.versionName},
        {QStringLiteral("version_type"), ph.versionType},
        {QStringLiteral("assets_index_name"), ph.assetsIndexName},
        {QStringLiteral("game_directory"), ph.gameDirectory},
        {QStringLiteral("assets_root"), ph.assetsDirectory},
        {QStringLiteral("game_assets"), ph.assetsDirectory},
        {QStringLiteral("launcher_name"), QStringLiteral("OpenBlockLauncher")},
        {QStringLiteral("launcher_version"), QString::fromUtf8(OPENBLOCK_VERSION)},
        {QStringLiteral("resolution_width"), QString::number(ph.resolutionWidth)},
        {QStringLiteral("resolution_height"), QString::number(ph.resolutionHeight)},
        {QStringLiteral("quickPlayPath"), QStringLiteral("quickPlayPath.json")},
        {QStringLiteral("quickPlaySingleplayer"), ph.quickPlayWorld},
        {QStringLiteral("quickPlayMultiplayer"),
         ph.quickPlayServer.isEmpty()
             ? QString()
             : ph.quickPlayServer + (ph.quickPlayPort.isEmpty() ? QString()
                                                                : u':' + ph.quickPlayPort)},
        {QStringLiteral("quickPlayRealms"), ph.quickPlayRealms},
        {QStringLiteral("quickPlaySingleplayerPort"), QStringLiteral("0")},
        {QStringLiteral("quickPlayMultiplayerPort"), ph.quickPlayPort},
        {QStringLiteral("clientid"), ph.clientId},
    };
    for (auto it = map.begin(); it != map.end(); ++it) {
        out.replace(QStringLiteral("${%1}").arg(it.key()), it.value());
    }
    return out;
}

QStringList CommandBuilder::authArgs(const Accounts::AuthSession& session, bool legacyLayout) {
    QStringList out;
    out << QStringLiteral("--username") << session.username;
    out << QStringLiteral("--uuid") << session.uuid;
    out << QStringLiteral("--accessToken") << session.accessToken;
    out << QStringLiteral("--userType") << session.userType;
    if (legacyLayout) out << QStringLiteral("--version") << QStringLiteral("${version_name}");
    return out;
}

QByteArray CommandBuilder::quickPlayJson(const LaunchPlaceholders& ph) {
    if (!ph.quickPlayEnabled()) return {};
    QJsonObject root;
    if (!ph.quickPlayWorld.isEmpty()) {
        QJsonObject sp;
        sp.insert(u"world", ph.quickPlayWorld);
        root.insert(u"singleplayer", sp);
    }
    if (!ph.quickPlayServer.isEmpty()) {
        QJsonObject mp;
        mp.insert(u"server", ph.quickPlayServer);
        if (!ph.quickPlayPort.isEmpty()) mp.insert(u"port", ph.quickPlayPort.toInt());
        root.insert(u"multiplayer", mp);
    }
    if (!ph.quickPlayRealms.isEmpty()) {
        QJsonObject realms;
        realms.insert(u"realm", ph.quickPlayRealms);
        root.insert(u"realms", realms);
    }
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QStringList CommandBuilder::evaluateArgs(const QList<Arg>& args, const RuleContext& ctx,
                                         const LaunchPlaceholders& ph) {
    QStringList out;
    for (const Arg& a : args) {
        if (!Rule::evaluateForArgs(a.rules, ctx)) continue;
        QStringList values;
        if (!a.value.isEmpty()) values << a.value;
        values += a.values;
        for (const QString& v : values) {
            QString arg = substitute(v, ph);
            if (arg.isEmpty() || arg.contains(QStringLiteral("${"))) continue;
            out << arg;
        }
    }
    return out;
}

QStringList CommandBuilder::gameArgs(const ResolvedProfile& profile,
                                     const LaunchPlaceholders& ph, const RuleContext& ctx) {
    QStringList out;
    // Modern profiles: structured args with rules (auth + window + quick play flags).
    out << evaluateArgs(profile.gameArgs, ctx, ph);
    // Legacy profiles (pre-1.13): minecraftArguments string.
    if (!profile.minecraftArguments.isEmpty()) {
        for (const QString& a : profile.minecraftArguments.split(u' ', Qt::SkipEmptyParts)) {
            const QString sub = substitute(a, ph);
            if (sub.contains(QStringLiteral("${"))) continue;
            out << sub;
        }
    }
    // Guarantee auth args exist (some old patches drop them from the template).
    const bool hasUsername = out.contains(QStringLiteral("--username"));
    if (!hasUsername) {
        Accounts::AuthSession session;
        session.username = ph.authPlayerName;
        session.uuid = ph.authUuid;
        session.accessToken = ph.authAccessToken;
        session.userType = ph.userType;
        out << authArgs(session, false);
    }
    // Custom resolution fallback (when the template lacks the feature block).
    if (ph.customResolution && ph.resolutionWidth > 0 && ph.resolutionHeight > 0 &&
        !out.contains(QStringLiteral("--width"))) {
        out << QStringLiteral("--width") << QString::number(ph.resolutionWidth);
        out << QStringLiteral("--height") << QString::number(ph.resolutionHeight);
    }
    if (ph.fullscreen && !out.contains(QStringLiteral("--fullscreen")))
        out << QStringLiteral("--fullscreen");
    return out;
}

BuildResult CommandBuilder::build(const ResolvedProfile& profile, const JvmOptions& options,
                                  const LaunchPlaceholders& ph, const QString& nativesDir,
                                  const QString& librariesDir, const QString& logConfigPath) {
    BuildResult result;
    if (profile.mainClass.isEmpty()) {
        result.error = QStringLiteral("Profile has no main class");
        return result;
    }
    if (options.javaPath.isEmpty()) {
        result.error = QStringLiteral("No Java executable configured");
        return result;
    }

    result.workingDirectory = ph.gameDirectory;
    result.nativesDir = nativesDir;

    RuleContext ctx = RuleContext::current(ph.demoMode, ph.customResolution);
    if (ph.quickPlayEnabled()) {
        if (!ph.quickPlayWorld.isEmpty())
            ctx.features << QStringLiteral("is_quick_play_singleplayer");
        if (!ph.quickPlayServer.isEmpty())
            ctx.features << QStringLiteral("is_quick_play_multiplayer");
        if (!ph.quickPlayRealms.isEmpty())
            ctx.features << QStringLiteral("is_quick_play_realms");
        ctx.features << QStringLiteral("has_quick_plays_support");
    }

    // ---- JVM arguments ----
    QStringList cmd;
    if (!options.wrapperCommand.isEmpty()) cmd << options.wrapperCommand;
    cmd << options.javaPath;
    cmd << QStringLiteral("-Xms%1M").arg(options.minMemoryMiB);
    cmd << QStringLiteral("-Xmx%1M").arg(options.maxMemoryMiB);
    if (!options.permGenMiB.isEmpty())
        cmd << QStringLiteral("-XX:PermSize=%1m").arg(options.permGenMiB);

    // Profile JVM args (rules evaluated here; ours own classpath/library-path/log4j).
    for (const Arg& a : profile.jvmArgs) {
        if (!Rule::evaluateForArgs(a.rules, ctx)) continue;
        QStringList values;
        if (!a.value.isEmpty()) values << a.value;
        values += a.values;
        for (const QString& v : values) {
            QString arg = substitute(v, ph);
            if (arg.isEmpty()) continue;
            if (arg == QStringLiteral("-cp") || arg == QStringLiteral("-classpath") ||
                arg == QStringLiteral("${classpath}"))
                continue;
            if (arg.contains(QStringLiteral("java.library.path"))) continue;
            if (arg.contains(QStringLiteral("log4j.configurationFile"))) continue;
            if (arg.contains(QStringLiteral("${"))) continue;  // unknown placeholder
            cmd << arg;
        }
    }
    for (const QString& a : options.extraJvmArgs) {
        if (!a.trimmed().isEmpty()) cmd << a.trimmed();
    }

    // Natives path.
    cmd << QStringLiteral("-Djava.library.path=%1").arg(nativesDir);

    // Logging config (log4j) when the profile provides one and the file exists.
    if (profile.loggingArgument.contains(QStringLiteral("log4j")) &&
        FS::isFile(logConfigPath)) {
        QString logArg = profile.loggingArgument;
        logArg.replace(QStringLiteral("${path}"), logConfigPath);
        result.logConfigArgument = logArg;
        cmd << logArg;
    }

    // ---- Classpath: client jar + applicable libraries in profile order ----
    QStringList entries;
    if (!ph.clientJarOverride.isEmpty() && FS::isFile(ph.clientJarOverride))
        entries << ph.clientJarOverride;
    for (const Library& lib : profile.applicableLibraries(ctx)) {
        const QString path = librariesDir + u'/' + lib.storagePath();
        if (!entries.contains(path)) entries << path;
    }
    result.classpath = entries;
    const QString sep =
#ifdef Q_OS_WIN
        QStringLiteral(";");
#else
        QStringLiteral(":");
#endif
    cmd << QStringLiteral("-cp") << entries.join(sep);

    // ---- Main class + legacy tweakers ----
    cmd << profile.mainClass;
    for (const QString& t : profile.tweakers) {
        cmd << QStringLiteral("--tweakClass") << t;
    }

    // ---- Game arguments ----
    cmd << gameArgs(profile, ph, ctx);

    result.commandLine = cmd;
    return result;
}

}  // namespace OpenBlock::Launch
