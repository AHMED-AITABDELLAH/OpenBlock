// modplatform/ForgeInstaller.cpp
#include "ForgeInstaller.h"

#include "LoaderMeta.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Logging.h"
#include "../net/Net.h"

#include <QDir>
#include <QEventLoop>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

namespace OpenBlock::ModPlatform {

using Minecraft::Library;
using Minecraft::VersionFile;

namespace {

bool downloadFile(const QString& url, const QString& dest, QString* error,
                  qint64 timeoutMs = 180000,
                  const QStringList& mirrorUrls = {},
                  const QString& expectedSha1 = {}) {
    if (FS::isFile(dest)) return true;
    Net::RequestSpec spec;
    spec.url = QUrl(url);
    // Verify the artifact when the metadata pins a SHA1: a repo that serves a
    // 200 with a WRONG-BUILD artifact (libraries.minecraft.net has done this
    // for mcp_config) must be rejected so the next candidate is tried.
    if (!expectedSha1.isEmpty()) {
        spec.hashMode = Net::HashMode::Sha1;
        spec.expectedHash = expectedSha1.toLower();
    }
    // libraries.minecraft.net no longer hosts third-party (Forge toolchain)
    // artifacts — try the Forge maven mirror for those before giving up.
    for (const QString& m : mirrorUrls) {
        if (QUrl(m) != QUrl(url)) spec.mirrors << m;
    }
    spec.destPath = dest;
    spec.cacheMode = Net::CacheMode::NoCache;
    spec.maxRetries = 2;
    spec.timeoutMs = int(timeoutMs);
    Net::NetRequest req(spec);
    QEventLoop loop;
    QObject::connect(&req, &Task::finished, [&](bool) { loop.quit(); });
    QTimer::singleShot(timeoutMs + 10000, &loop, &QEventLoop::quit);
    req.start();
    loop.exec();
    if (!req.succeeded()) {
        if (error) *error = req.failReason();
        return false;
    }
    return true;
}

/// Download a maven library into the shared store (Forge installer libraries).
/// Repo order mirrors the official installer: the profile "url" (defaulting to
/// libraries.minecraft.net), then maven.minecraftforge.net, then Maven Central
/// (fastcsv/javaxdelta/lzma-java live there, not on either of the others), and
/// finally the installer jar's embedded maven/ folder.
bool downloadLibrary(const QJsonObject& libJson, const QString& librariesDir,
                     const QString& osName, QString* error,
                     const QString& installerPath = {}) {
    const QString name = Json::getString(libJson, "name");
    const Library lib = [&] {
        Library l;
        l.name = name;
        l.coords = Minecraft::MavenKoordinate::fromString(name);
        return l;
    }();
    if (!lib.coords.isValid()) return false;
    QString url = Json::getString(libJson, "url");
    if (!url.isEmpty() && !url.endsWith(u'/')) url += u'/';
    const QString rel = lib.coords.path();
    const QString dest = librariesDir + u'/' + rel;
    if (FS::isFile(dest)) return true;
    const QString expectedSha1 =
        Json::getString(Json::getObject(Json::getObject(libJson, "downloads"),
                                        "artifact"),
                        "sha1").toLower();
    const QString mojangBase = QStringLiteral("https://libraries.minecraft.net/");
    const QString forgeMaven = QStringLiteral("https://maven.minecraftforge.net/");
    const QString central = QStringLiteral("https://repo1.maven.org/maven2/");
    QStringList candidates;
    if (!url.isEmpty()) candidates << url + rel;
    candidates << mojangBase + rel << forgeMaven + rel << central + rel;
    candidates.removeDuplicates();
    QString lastErr;
    bool fetched = false;
    for (const QString& candidate : candidates) {
        QString dlErr;
        if (downloadFile(candidate, dest, &dlErr, 180000, {}, expectedSha1)) {
            fetched = true;
            break;
        }
        lastErr = dlErr;
    }
    // Last resort: installers embed their toolchain under maven/<rel>.
    if (!fetched && !installerPath.isEmpty() && FS::isFile(installerPath)) {
        bool zipOk = false;
        const QByteArray embedded =
            FS::readZipEntry(installerPath, QStringLiteral("maven/") + rel, &zipOk);
        if (zipOk && !embedded.isEmpty())
            fetched = FS::atomicWrite(dest, embedded, &lastErr);
    }
    if (!fetched) {
        if (error) *error = QStringLiteral("Cannot fetch %1: %2").arg(name, lastErr);
        return false;
    }
    // Checksums from "checksums"/"checksumsSha1" if present.
    const QString sha1 = Json::getString(libJson, "checksumsSha1");
    if (!sha1.isEmpty() && !FS::verifyHash(dest, sha1)) {
        if (error) *error = QStringLiteral("Library checksum mismatch: %1").arg(name);
        return false;
    }
    return true;
}

}  // namespace

QString ForgeInstaller::substituteData(const QString& arg, const QJsonObject& data,
                                       const Options& options, const QJsonObject& dataMap) {
    QString out = arg;
    // {LIBRARY_DIR}, {MINECRAFT_VERSION}, {ROOT}, {MINECRAFT_JAR}, {SIDE},
    // {BINPATCH}, {INSTALLER}... values come from the profile "data" map which may
    // itself contain strings or objects with client/server values.
    for (auto it = dataMap.begin(); it != dataMap.end(); ++it) {
        QString value;
        const QJsonValue v = it.value();
        if (v.isObject()) {
            // {"client": "...", "server": "..."} — installer-side run uses client.
            value = Json::getString(v.toObject(), "client");
        } else if (v.isString()) {
            value = v.toString();
        }
        // Values may reference executable output paths written verbatim.
        // Official semantics:
        //   "[g:a:v[:c][@ext]]" -> path of that artifact in the library store
        //      (input artifacts were downloaded; outputs point at where the
        //      producing processor will write them)
        //   "/data/..." -> relative to the extracted installer directory
        if (value.startsWith(u'[') && value.endsWith(u']')) {
            const Minecraft::MavenKoordinate coords =
                Minecraft::MavenKoordinate::fromString(
                    value.mid(1, value.size() - 2));
            if (coords.isValid())
                value = options.librariesDir + u'/' + coords.path();
        } else if (value.startsWith(u'/')) {
            const QString workDir =
                options.cacheDir + QStringLiteral("/forge-work");
            if (!FS::isFile(value) && FS::isFile(workDir + value))
                value = workDir + value;
        }
        out.replace(QStringLiteral("{%1}").arg(it.key()), value);
    }
    out.replace(QStringLiteral("{MINECRAFT_JAR}"), options.clientJarPath);
    out.replace(QStringLiteral("{ROOT}"), options.cacheDir);
    out.replace(QStringLiteral("{LIBRARY_DIR}"), options.librariesDir);
    out.replace(QStringLiteral("{SIDE}"), QStringLiteral("client"));
    out.replace(QStringLiteral("{INSTALLER}"),
                options.cacheDir + QStringLiteral("/forge-installer.jar"));
    // Token resolution through the data map string values.
    Q_UNUSED(data);
    // Official installer rule for the bracket artifact syntax "[g:a:v[:c][@ext]]"
    // appearing directly in a processor argument (e.g. ConsoleTool MCP_DATA
    // --input [de.oceanlabs.mcp:mcp_config:...@zip]): resolve to the library
    // store path. Data-map values were resolved above; args come through here.
    if (out.startsWith(u'[') && out.endsWith(u']')) {
        const Minecraft::MavenKoordinate coords =
            Minecraft::MavenKoordinate::fromString(out.mid(1, out.size() - 2));
        if (coords.isValid()) return options.librariesDir + u'/' + coords.path();
    }
    return out;
}

ForgeInstaller::Result ForgeInstaller::runProcessors(const QJsonObject& installProfile,
                                                     const Options& options,
                                                     QString* errorOut,
                                                     ProgressFn progress) {
    const QJsonArray processors = Json::getArray(installProfile, "processors");
    const QJsonObject data = Json::getObject(installProfile, "data");
    for (int i = 0; i < processors.size(); ++i) {
        const QJsonObject proc = processors[i].toObject();
        if (progress) progress(QStringLiteral("Processor %1/%2").arg(i + 1).arg(processors.size()),
                               double(i) / double(processors.size()));
        const QString mainField = Json::getString(proc, "main");
        // Side filter: "sides": ["client","server"] — absent = both. Skip
        // processors that do not apply to a client install (e.g. BUNDLER_EXTRACT).
        const QJsonArray sides = Json::getArray(proc, "sides");
        if (!sides.isEmpty()) {
            bool forClient = false;
            for (const QJsonValue& sv : sides) {
                if (sv.toString() == QStringLiteral("client")) forClient = true;
            }
            if (!forClient) continue;
        }
        const QString sha = Json::getString(proc, "sha256");
        QJsonObject procObj = proc;
        procObj.insert(u"sha256", sha);

        // Classpath: "classpath" entry + "libs" array.
        QStringList cp;
        const QJsonArray cpArr = Json::getArray(proc, "classpath");
        for (const QJsonValue& c : cpArr) {
            const Library lib = [&] {
                Library l;
                l.name = c.toString();
                l.coords = Minecraft::MavenKoordinate::fromString(c.toString());
                return l;
            }();
            if (lib.coords.isValid()) cp << options.librariesDir + u'/' + lib.coords.path();
        }
        // The processor's own jar ("jar": maven coord) — appended after classpath.
        const QString jarCoord = Json::getString(proc, "jar");
        const QString jarPath = [&]() -> QString {
            if (jarCoord.isEmpty()) return {};
            Minecraft::MavenKoordinate c =
                Minecraft::MavenKoordinate::fromString(jarCoord);
            if (!c.isValid()) return {};
            return options.librariesDir + u'/' + c.path();
        }();
        if (!jarPath.isEmpty()) cp << jarPath;
        const QJsonArray libs = Json::getArray(proc, "libs");  // legacy format
        for (const QJsonValue& l : libs) {
            const QString n = l.toObject().value(u"name").toString();
            const Library lib = [&] {
                Library ll;
                ll.name = n;
                ll.coords = Minecraft::MavenKoordinate::fromString(n);
                return ll;
            }();
            if (lib.coords.isValid()) cp << options.librariesDir + u'/' + lib.coords.path();
        }

        // Args: substitution over strings.
        QStringList args;
        for (const QJsonValue& a : Json::getArray(proc, "args")) {
            const QString sub = substituteData(a.toString(), QJsonObject(), options, data);
            args << sub;
        }

        // Processor library downloads happen in install() before this (all profile
        // libraries are pre-downloaded). Run:
        QProcess java;
        QStringList cmd{options.javaPath};
        // Special-case JVM args (keys ending in ".jvm").
        for (auto it = procObj.begin(); it != procObj.end(); ++it) {
            if (it.key().endsWith(QStringLiteral(".jvm")) && it.value().isString())
                cmd << it.value().toString();
        }
        // Main class: explicit field, else the Main-Class of the processor jar
        // (modern installers omit "main").
        QString main = mainField;
        if (main.isEmpty() && !jarPath.isEmpty()) {
            QProcess unzip;
            unzip.start(QStringLiteral("unzip"),
                        {QStringLiteral("-p"), jarPath,
                         QStringLiteral("META-INF/MANIFEST.MF")});
            if (unzip.waitForFinished(15000) && unzip.exitCode() == 0) {
                const QString manifest =
                    QString::fromUtf8(unzip.readAllStandardOutput());
                const QRegularExpression re(
                    QStringLiteral("Main-Class:\\s*([^\\r\\n]+)"));
                const QRegularExpressionMatch m = re.match(manifest);
                if (m.hasMatch()) main = m.captured(1).trimmed();
            }
        }
        if (main.isEmpty()) {
            if (errorOut)
                *errorOut = QStringLiteral("Processor %1 has no resolvable main class")
                                .arg(jarCoord);
            return Result::ProcessorFailed;
        }
        // Official installer idempotency: a processor whose declared outputs
        // already exist and hash-verify is skipped entirely (re-runnable
        // installs; the *_SHA entries in the data map are the expected hashes).
        const QJsonObject outputs = Json::getObject(proc, "outputs");
        if (!outputs.isEmpty()) {
            bool allVerify = true;
            for (auto it = outputs.begin(); it != outputs.end(); ++it) {
                const QString path = substituteData(it.key(), QJsonObject(), options, data);
                const QString expected =
                    substituteData(it.value().toString(), QJsonObject(), options, data);
                if (!FS::isFile(path) ||
                    (!expected.isEmpty() && !FS::verifyHash(path, expected))) {
                    allVerify = false;
                    break;
                }
            }
            if (allVerify) {
                OBLOG_INFO("forge", QStringLiteral("processor %1: outputs verified, skipping")
                                       .arg(main));
                continue;
            }
        }
        cmd << QStringLiteral("-cp") << cp.join(QStringLiteral(":")) << main;
        cmd << args;
        OBLOG_INFO("forge", QStringLiteral("processor: %1").arg(main));
        java.start(cmd.first(), cmd.mid(1));
        if (!java.waitForStarted(15000)) {
            if (errorOut) *errorOut = QStringLiteral("Processor %1 failed to start").arg(main);
            return Result::ProcessorFailed;
        }
        if (!java.waitForFinished(600000)) {
            java.kill();
            if (errorOut) *errorOut = QStringLiteral("Processor %1 timed out").arg(main);
            return Result::ProcessorFailed;
        }
        if (java.exitCode() != 0) {
            if (errorOut)
                *errorOut = QStringLiteral("Processor %1 exited %2: %3")
                                .arg(main)
                                .arg(java.exitCode())
                                .arg(QString::fromUtf8(java.readAllStandardError().left(2000)));
            return Result::ProcessorFailed;
        }
        // Verify outputs when specified: {"<path-token>": "<hash-token>"} —
        // BOTH sides go through substituteData: the key resolves to a real
        // path, and the value ("{MAPPINGS_SHA}") resolves to the hex hash
        // stored in the profile's data map.
        for (auto it = outputs.begin(); it != outputs.end(); ++it) {
            const QString path = substituteData(it.key(), QJsonObject(), options, data);
            QString expected =
                substituteData(it.value().toString(), QJsonObject(), options, data);
            // The official profile wraps SHA pins in literal quotes
            // ("'a9852bd9…'") — strip them (plus whitespace) or the comparison
            // can never succeed even for a byte-perfect output.
            expected = expected.trimmed();
            while (expected.length() >= 2 &&
                   ((expected.startsWith(u'\'') && expected.endsWith(u'\'')) ||
                    (expected.startsWith(u'"') && expected.endsWith(u'"')))) {
                expected = expected.mid(1, expected.length() - 2).trimmed();
            }
            if (!FS::isFile(path)) {
                if (errorOut) *errorOut = QStringLiteral("Processor output missing: %1").arg(path);
                return Result::VerificationFailed;
            }
            if (!expected.isEmpty() && !FS::verifyHash(path, expected)) {
                if (errorOut) *errorOut = QStringLiteral("Processor output hash mismatch: %1").arg(path);
                return Result::VerificationFailed;
            }
        }
    }
    if (progress) progress(QStringLiteral("Processors complete"), 1.0);
    return Result::Success;
}

ForgeInstaller::Result ForgeInstaller::install(const Options& options, QByteArray* patchJsonOut,
                                               QString* errorOut, ProgressFn progress) {
    if (progress) progress(QStringLiteral("Downloading installer"), 0.0);
    const QString installerPath =
        options.cacheDir + QStringLiteral("/forge-installer.jar");
    // NeoForge vs Forge: installer URL differs; caller picks via forgeVersion shape.
    const bool isNeo = options.forgeVersion.contains(u"neoforge") ||
                       options.mcVersion.startsWith(QStringLiteral("20.")) ||
                       !options.forgeVersion.contains(u"forge");
    const QString url =
        isNeo ? LoaderMeta::neoForgeInstallerUrl(options.mcVersion, options.forgeVersion)
              : LoaderMeta::forgeInstallerUrl(options.mcVersion, options.forgeVersion);
    if (options.offline && !FS::isFile(installerPath)) {
        if (errorOut) *errorOut = QStringLiteral("Offline: installer not cached");
        return Result::DownloadFailed;
    }
    if (!downloadFile(url, installerPath, errorOut)) return Result::DownloadFailed;

    if (progress) progress(QStringLiteral("Extracting installer"), 0.1);
    const QString workDir = options.cacheDir + QStringLiteral("/forge-work");
    FS::removeDirectoryRecursive(workDir);
    if (!FS::extractZip(installerPath, workDir, errorOut)) return Result::BadInstaller;

    const QByteArray profileBytes =
        FS::readBinaryFile(workDir + QStringLiteral("/install_profile.json"));
    const QByteArray versionBytes =
        FS::readBinaryFile(workDir + QStringLiteral("/version.json"));
    const QJsonObject profile = Json::parseObject(profileBytes);
    if (profile.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("install_profile.json missing/corrupt");
        return Result::BadInstaller;
    }

    if (progress) progress(QStringLiteral("Downloading processor libraries"), 0.2);
    // Artifacts referenced in the data map as "[...]" are either real inputs
    // (downloadable) or processor OUTPUTS (e.g. forge-...-client.jar, which is
    // not published anywhere and gets written by the binarypatcher). A data
    // artifact that cannot be downloaded is therefore not fatal — the processor
    // chain produces it locally and the output verification catches breakage.
    QStringList dataArtifactNames;
    const QJsonObject dataObj = Json::getObject(profile, "data");
    for (auto it = dataObj.begin(); it != dataObj.end(); ++it) {
        const QJsonValue v = it.value();
        const QString s = v.isObject() ? v.toObject().value(u"client").toString()
                                       : v.toString();
        if (s.startsWith(u'[') && s.endsWith(u']'))
            dataArtifactNames << s.mid(1, s.size() - 2);
    }
    // Download all profile libraries (install_profile "libraries").
    for (const QJsonValue& lv : Json::getArray(profile, "libraries")) {
        QString libErr;
        const QString libName = lv.toObject().value(u"name").toString();
        if (!downloadLibrary(lv.toObject(), options.librariesDir, QStringLiteral("linux"),
                             &libErr, installerPath)) {
            if (!dataArtifactNames.contains(libName)) {
                if (errorOut) *errorOut = libErr;
                return Result::DownloadFailed;
            }
            // Output artifact: expected to be produced by a processor.
        }
    }
    // Also the version.json libraries (they are the run-time patch libs). They
    // include the forge client artifact which the processors produce LATER in
    // this install run — skip unresolvable data artifacts here too.
    const QJsonObject versionObj = Json::parseObject(versionBytes);
    if (!versionObj.isEmpty()) {
        for (const QJsonValue& lv : Json::getArray(versionObj, "libraries")) {
            QString libErr;
            const QString libName = lv.toObject().value(u"name").toString();
            if (!downloadLibrary(lv.toObject(), options.librariesDir, QStringLiteral("linux"),
                                 &libErr, installerPath)) {
                if (!dataArtifactNames.contains(libName)) {
                    if (errorOut) *errorOut = libErr;
                    return Result::DownloadFailed;
                }
            }
        }
    }

    // Run processors (modern installers).
    if (Json::has(profile, "processors") && !Json::getArray(profile, "processors").isEmpty()) {
        if (progress) progress(QStringLiteral("Running processors"), 0.3);
        const Result r = runProcessors(profile, options, errorOut, progress);
        if (r != Result::Success) return r;
    } else if (!Json::has(profile, "versionInfo")) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported installer layout");
        return Result::Unsupported;
    }

    // The component patch = version.json when present, else profile.versionInfo.
    QByteArray patch;
    if (!versionBytes.isEmpty()) {
        patch = versionBytes;
    } else {
        patch = QJsonDocument(Json::getObject(profile, "versionInfo")).toJson();
    }
    if (patchJsonOut) *patchJsonOut = patch;

    if (progress) progress(QStringLiteral("Forge installed"), 1.0);
    return Result::Success;
}

}  // namespace OpenBlock::ModPlatform
