// minecraft/VersionFile.cpp
#include "VersionFile.h"

#include "../core/Json.h"

namespace OpenBlock::Minecraft {

namespace {

QList<Arg> parseArgs(const QJsonObject& obj, const char* key) {
    QList<Arg> out;
    const QJsonValue v = obj.value(QLatin1String(key));
    if (!v.isArray()) return out;
    for (const QJsonValue& e : v.toArray()) {
        if (e.isString()) {
            Arg a;
            a.value = e.toString();
            out.push_back(a);
        } else if (e.isObject()) {
            const QJsonObject o = e.toObject();
            Arg a;
            const QJsonValue val = o.value(u"value");
            if (val.isString()) {
                a.value = val.toString();
            } else if (val.isArray()) {
                for (const QJsonValue& s : val.toArray()) a.values << s.toString();
            }
            if (o.contains(u"rules") && o.value(u"rules").isArray()) a.rules = o.value(u"rules").toArray();
            out.push_back(a);
        }
    }
    return out;
}

QJsonArray argsToRuleArrayLegacy() { return {}; }

}  // namespace

QString Library::nativesClassifier(const QString& os) const {
    if (natives.contains(os)) return natives.value(os);
    // Modern classifier naming: "<artifact>-natives-<os>".
    return {};
}

DownloadInfo Library::downloadFor(const QString& os) const {
    const QString classifier = nativesClassifier(os);
    if (!classifier.isEmpty() && classifiers.contains(classifier)) {
        return classifiers.value(classifier);
    }
    if (artifact.valid()) return artifact;
    // Legacy: construct URL from maven coordinates + base url.
    DownloadInfo d;
    QString base = legacyUrlBase;
    if (base.isEmpty()) base = QStringLiteral("https://libraries.minecraft.net/");
    if (!base.endsWith(u'/')) base += u'/';
    d.url = base + storagePath();
    return d;
}

QString Library::storagePath() const {
    if (artifact.valid() && !artifact.url.isEmpty()) {
        // Extract path part after the domain.
        const QString url = artifact.url;
        const qsizetype idx = url.indexOf(u"/maven/", 8);
        if (idx > 0) return url.mid(idx + 7);
        const QUrl u(url);
        const QString path = u.path();
        // Path usually starts with "/maven/..." for Mojang-hosted libs.
        if (path.startsWith(QStringLiteral("/maven/"))) return path.mid(7);
        if (path.startsWith(u'/')) return path.mid(1);
        return path;
    }
    return coords.path();
}

std::optional<VersionFile> VersionFile::parse(const QByteArray& json, QString* parseError) {
    const QJsonObject obj = Json::parseObject(json, parseError);
    if (obj.isEmpty() && parseError && !parseError->isEmpty()) return std::nullopt;
    return parse(obj, parseError);
}

std::optional<VersionFile> VersionFile::parse(const QJsonObject& obj, QString* parseError) {
    if (obj.isEmpty()) {
        if (parseError) *parseError = QStringLiteral("Version JSON is empty or not an object");
        return std::nullopt;
    }
    VersionFile vf;
    vf.id = Json::getString(obj, "id");
    vf.type = Json::getString(obj, "type");
    vf.time = Json::getString(obj, "time");
    vf.releaseTime = Json::getString(obj, "releaseTime");
    vf.mainClass = Json::getString(obj, "mainClass");
    vf.inheritsFrom = Json::getString(obj, "inheritsFrom");
    vf.jarOverride = Json::getString(obj, "jar");
    vf.assetsId = Json::getString(obj, "assets");
    vf.minecraftArguments = Json::getString(obj, "minecraftArguments");

    // assetIndex
    if (Json::has(obj, "assetIndex")) {
        const QJsonObject ai = Json::getObject(obj, "assetIndex");
        vf.assetIndex.id = Json::getString(ai, "id");
        vf.assetIndex.url = Json::getString(ai, "url");
        vf.assetIndex.sha1 = Json::getString(ai, "sha1");
        vf.assetIndex.size = Json::getInt64(ai, "size");
        vf.assetIndex.totalSize = Json::getInt64(ai, "totalSize");
    }

    // javaVersion
    if (Json::has(obj, "javaVersion")) {
        vf.javaMajor = Json::getInt(Json::getObject(obj, "javaVersion"), "majorVersion", 0);
    }

    // downloads.client
    if (Json::has(obj, "downloads")) {
        const QJsonObject downloads = Json::getObject(obj, "downloads");
        if (Json::has(downloads, "client")) {
            const QJsonObject c = Json::getObject(downloads, "client");
            vf.clientDownload.url = Json::getString(c, "url");
            vf.clientDownload.sha1 = Json::getString(c, "sha1");
            vf.clientDownload.size = Json::getInt64(c, "size");
        }
    }

    // logging config — logging.client = { argument, file: {id, sha1, size, url}, type }
    if (Json::has(obj, "logging")) {
        const QJsonObject logging = Json::getObject(obj, "logging");
        if (Json::has(logging, "client")) {
            const QJsonObject lc = Json::getObject(logging, "client");
            vf.loggingArgument = Json::getString(lc, "argument");
            if (Json::has(lc, "file")) {
                const QJsonObject lf = Json::getObject(lc, "file");
                vf.loggingFileId = Json::getString(lf, "id");
                vf.loggingFile.url = Json::getString(lf, "url");
                vf.loggingFile.sha1 = Json::getString(lf, "sha1");
                vf.loggingFile.size = Json::getInt64(lf, "size");
            }
        }
    }

    // libraries
    if (Json::has(obj, "libraries")) {
        const QJsonArray libs = Json::getArray(obj, "libraries");
        for (const QJsonValue& lv : libs) {
            if (!lv.isObject()) continue;
            const QJsonObject lo = lv.toObject();
            Library lib;
            lib.name = Json::getString(lo, "name");
            lib.coords = MavenKoordinate::fromString(lib.name);
            if (!lib.coords.isValid()) continue;  // defensive: skip malformed entries
            if (Json::has(lo, "rules")) lib.rules = Json::getArray(lo, "rules");
            if (Json::has(lo, "natives") && Json::getObject(lo, "natives").size() > 0) {
                const QJsonObject natives = Json::getObject(lo, "natives");
                for (auto it = natives.begin(); it != natives.end(); ++it)
                    lib.natives.insert(it.key(), it.value().toString());
            }
            if (Json::has(lo, "url")) lib.legacyUrlBase = Json::getString(lo, "url");
            if (Json::has(lo, "downloads")) {
                const QJsonObject dl = Json::getObject(lo, "downloads");
                if (Json::has(dl, "artifact")) {
                    const QJsonObject a = Json::getObject(dl, "artifact");
                    lib.artifact.url = Json::getString(a, "url");
                    lib.artifact.sha1 = Json::getString(a, "sha1");
                    lib.artifact.size = Json::getInt64(a, "size");
                }
                if (Json::has(dl, "classifiers")) {
                    const QJsonObject cls = Json::getObject(dl, "classifiers");
                    for (auto it = cls.begin(); it != cls.end(); ++it) {
                        const QJsonObject c = it.value().toObject();
                        DownloadInfo di;
                        di.url = Json::getString(c, "url");
                        di.sha1 = Json::getString(c, "sha1");
                        di.size = Json::getInt64(c, "size");
                        lib.classifiers.insert(it.key(), di);
                    }
                }
            }
            if (Json::has(lo, "extract")) {
                const QJsonObject ex = Json::getObject(lo, "extract");
                const QStringList exclude = Json::getStringList(ex, "exclude");
                lib.extractExcludeMetaInf =
                    exclude.isEmpty() || exclude.contains(QStringLiteral("META-INF/"));
            }
            vf.libraries.push_back(lib);
        }
    }

    // arguments (modern) — both game and jvm
    if (Json::has(obj, "arguments")) {
        const QJsonObject args = Json::getObject(obj, "arguments");
        vf.gameArgs = parseArgs(args, "game");
        vf.jvmArgs = parseArgs(args, "jvm");
    }

    // +tweakers (Fabric/LiteLoader patches may provide "+tweakers")
    if (Json::has(obj, "+tweakers")) {
        vf.tweakers = Json::getStringList(obj, "+tweakers");
    }

    return vf;
}

void VersionFile::applyPatch(const VersionFile& patch) {
    // Libraries: append; an existing entry with the same coordinates (group:artifact,
    // ignoring version — loader patches upgrade libraries) is replaced by the patch's.
    auto sameCoords = [](const Library& a, const Library& b) {
        if (a.coords.isValid() && b.coords.isValid()) {
            return a.coords.group == b.coords.group && a.coords.artifact == b.coords.artifact &&
                   a.coords.classifier == b.coords.classifier;
        }
        return a.name == b.name;
    };
    for (const Library& pl : patch.libraries) {
        for (int i = libraries.size() - 1; i >= 0; --i) {
            if (sameCoords(libraries[i], pl)) libraries.removeAt(i);
        }
        libraries.push_back(pl);
    }
    // Args: append.
    for (const Arg& a : patch.gameArgs) gameArgs.push_back(a);
    for (const Arg& a : patch.jvmArgs) jvmArgs.push_back(a);
    for (const QString& t : patch.tweakers) tweakers.push_back(t);
    // Legacy minecraftArguments: append with a space (loader args come after vanilla's).
    if (!patch.minecraftArguments.isEmpty()) {
        minecraftArguments =
            minecraftArguments.isEmpty()
                ? patch.minecraftArguments
                : minecraftArguments + u' ' + patch.minecraftArguments;
    }
    // Scalar overrides: patch wins when non-empty / non-zero.
    if (!patch.mainClass.isEmpty()) mainClass = patch.mainClass;
    if (!patch.jarOverride.isEmpty()) jarOverride = patch.jarOverride;
    if (patch.assetIndex.valid()) assetIndex = patch.assetIndex;
    if (!patch.assetsId.isEmpty()) assetsId = patch.assetsId;
    if (patch.javaMajor > javaMajor) javaMajor = patch.javaMajor;
    if (!patch.loggingArgument.isEmpty()) {
        loggingArgument = patch.loggingArgument;
        loggingFile = patch.loggingFile;
        loggingFileId = patch.loggingFileId;
    }
    if (patch.clientDownload.valid()) clientDownload = patch.clientDownload;
    // NOTE: the patch's `id` is its own component id — the merged (base) version id
    // is deliberately preserved so the client jar and metadata stay correct.
}

}  // namespace OpenBlock::Minecraft
