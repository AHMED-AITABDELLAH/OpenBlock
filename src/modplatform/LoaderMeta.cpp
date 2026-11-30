// modplatform/LoaderMeta.cpp
#include "LoaderMeta.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Paths.h"
#include "../net/Net.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QEventLoop>
#include <QTimer>
#include <QUrl>

namespace OpenBlock::ModPlatform {

QByteArray LoaderMeta::cachedGet(const QString& url, QString* error) {
    Net::RequestSpec spec;
    spec.url = QUrl(url);
    spec.cacheMode = Net::CacheMode::Default;
    spec.maxRetries = 1;
    spec.timeoutMs = 20000;
    Net::NetRequest req(spec);
    QEventLoop loop;
    QObject::connect(&req, &Task::finished, [&](bool) { loop.quit(); });
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    req.start();
    loop.exec();
    if (!req.succeeded()) {
        if (error) *error = req.failReason();
        return {};
    }
    return req.data();
}

QList<LoaderVersion> LoaderMeta::fabricVersions(bool allowNetwork) {
    QList<LoaderVersion> out;
    const QByteArray bytes =
        cachedGet(QStringLiteral("https://meta.fabricmc.net/v2/versions/loader"));
    if (bytes.isEmpty()) return out;
    const QJsonArray arr = Json::parseArray(bytes);
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        LoaderVersion lv;
        lv.version = Json::getString(o, "version");
        lv.stable = Json::getBool(o, "stable");
        if (!lv.version.isEmpty()) out.push_back(lv);
    }
    return out;
}

QStringList LoaderMeta::fabricMcVersions(bool allowNetwork) {
    QStringList out;
    const QByteArray bytes =
        cachedGet(QStringLiteral("https://meta.fabricmc.net/v2/versions/game"));
    if (bytes.isEmpty()) return out;
    for (const QJsonValue& v : Json::parseArray(bytes)) {
        const QJsonObject o = v.toObject();
        if (Json::getBool(o, "stable")) out << Json::getString(o, "version");
    }
    return out;
}

QList<LoaderVersion> LoaderMeta::quiltVersions(bool allowNetwork) {
    QList<LoaderVersion> out;
    const QByteArray bytes =
        cachedGet(QStringLiteral("https://meta.quiltmc.org/v3/versions/loader"));
    if (bytes.isEmpty()) return out;
    for (const QJsonValue& v : Json::parseArray(bytes)) {
        const QJsonObject o = v.toObject();
        LoaderVersion lv;
        lv.version = Json::getString(o, "version");
        lv.stable = Json::getBool(o, "stable");
        if (!lv.version.isEmpty()) out.push_back(lv);
    }
    return out;
}

bool LoaderMeta::fabricPatch(const QString& mcVersion, const QString& loaderVersion,
                             QByteArray* patchJsonOut, QString* error) {
    const QByteArray bytes = cachedGet(
        QStringLiteral("https://meta.fabricmc.net/v2/versions/loader/%1/%2/profile/json")
            .arg(mcVersion, loaderVersion),
        error);
    if (bytes.isEmpty()) return false;
    const QJsonObject obj = Json::parseObject(bytes, error);
    if (obj.isEmpty()) return false;
    if (Json::getString(obj, "inheritsFrom") != mcVersion) {
        if (error) *error = QStringLiteral("Fabric profile does not inherit from %1").arg(mcVersion);
        return false;
    }
    if (patchJsonOut) *patchJsonOut = bytes;
    return true;
}

bool LoaderMeta::quiltPatch(const QString& mcVersion, const QString& loaderVersion,
                            QByteArray* patchJsonOut, QString* error) {
    const QByteArray bytes = cachedGet(
        QStringLiteral("https://meta.quiltmc.org/v3/versions/loader/%1/%2/profile/json")
            .arg(mcVersion, loaderVersion),
        error);
    if (bytes.isEmpty()) return false;
    const QJsonObject obj = Json::parseObject(bytes, error);
    if (obj.isEmpty()) return false;
    if (patchJsonOut) *patchJsonOut = bytes;
    return true;
}

bool LoaderMeta::forgePromotions(const QString& mcVersion, ForgePromotions* out,
                                 QString* error) {
    const QByteArray bytes = cachedGet(
        QStringLiteral("https://files.minecraftforge.net/net/minecraftforge/forge/"
                       "promotions_slim.json"),
        error);
    if (bytes.isEmpty()) return false;
    const QJsonObject root = Json::parseObject(bytes, error);
    const QJsonObject promos = Json::getObject(root, "promos");
    const QString key = mcVersion + QStringLiteral("-recommended");
    const QString keyLatest = mcVersion + QStringLiteral("-latest");
    if (out) {
        out->recommended = Json::getString(promos, key.toUtf8().constData());
        out->latest = Json::getString(promos, keyLatest.toUtf8().constData());
    }
    return true;
}

QStringList LoaderMeta::forgeVersions(const QString& mcVersion, bool allowNetwork) {
    QStringList out;
    ForgePromotions p;
    if (!forgePromotions(mcVersion, &p)) return out;
    // promotions_slim only carries recommended/latest; the full list needs the
    // maven metadata. Use maven-metadata.xml on files.minecraftforge.net.
    const QByteArray bytes = cachedGet(
        QStringLiteral("https://maven.minecraftforge.net/net/minecraftforge/forge/"
                       "maven-metadata.xml"),
        nullptr);
    if (!bytes.isEmpty()) {
        // Minimal XML scan: <version>1.20.4-forge-49.0.30</version>
        static const QRegularExpression re(
            QStringLiteral("<version>(%1-forge-[^<]+)</version>").arg(QRegularExpression::escape(mcVersion)));
        QRegularExpressionMatchIterator it = re.globalMatch(QString::fromUtf8(bytes));
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            out << m.captured(1);
        }
    }
    if (out.isEmpty()) {
        if (!p.recommended.isEmpty()) out << mcVersion + u'-' + p.recommended;
        if (!p.latest.isEmpty() && p.latest != p.recommended)
            out << mcVersion + u'-' + p.latest;
    }
    return out;
}

QStringList LoaderMeta::neoForgeVersions(const QString& mcVersion, bool allowNetwork) {
    QStringList out;
    const QByteArray bytes = cachedGet(
        QStringLiteral("https://maven.neoforged.net/releases/net/neoforged/neoforge/"
                       "maven-metadata.xml"),
        nullptr);
    if (bytes.isEmpty()) return out;
    static const QRegularExpression re(QStringLiteral("<version>(%1[^<]*)</version>")
                                           .arg(QRegularExpression::escape(mcVersion)));
    QRegularExpressionMatchIterator it = re.globalMatch(QString::fromUtf8(bytes));
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out << m.captured(1);
    }
    return out;
}

QString LoaderMeta::forgeInstallerUrl(const QString& mcVersion, const QString& forgeVersion) {
    // Maven layout: net/minecraftforge/forge/{mc}-{n}/forge-{mc}-{n}-installer.jar
    // e.g. 1.20.4-49.2.13 / forge-1.20.4-49.2.13-installer.jar. The input may be
    // "49.2.13" or the full id "1.20.4-forge-49.2.13" — strip the "-forge-" infix.
    QString n = forgeVersion;
    const QString infix = mcVersion + QStringLiteral("-forge-");
    if (n.startsWith(infix)) n = n.mid(infix.size());
    else if (n.startsWith(mcVersion + u'-')) n = n.mid(mcVersion.size() + 1);
    const QString full = mcVersion + u'-' + n;
    return QStringLiteral("https://maven.minecraftforge.net/net/minecraftforge/forge/%1/"
                          "forge-%1-installer.jar")
        .arg(full);
}

QString LoaderMeta::neoForgeInstallerUrl(const QString& mcVersion, const QString& neoVersion) {
    return QStringLiteral("https://maven.neoforged.net/releases/net/neoforged/neoforge/%1/"
                          "neoforge-%1-installer.jar")
        .arg(neoVersion);
}

bool LoaderMeta::neoForgePatch(const QString& mcVersion, const QString& neoVersion,
                               QByteArray* patchJsonOut, QString* error) {
    // Modern NeoForge publishes -client.jar and the version JSON is fetched from
    // the installer's version.json inside the jar; the lightweight path uses the
    // "-universal" jar's version.json when published (post-20.2 scheme).
    const QString clientUrl =
        QStringLiteral("https://maven.neoforged.net/releases/net/neoforged/neoforge/%1/"
                       "neoforge-%1-client.jar")
            .arg(neoVersion);
    const QString clientPath =
        Paths::metaCacheDir() + QStringLiteral("/neoforge/") + neoVersion +
        QStringLiteral("-client.jar");
    if (!FS::isFile(clientPath)) {
        Net::RequestSpec spec;
        spec.url = QUrl(clientUrl);
        spec.destPath = clientPath;
        spec.cacheMode = Net::CacheMode::NoCache;
        spec.maxRetries = 1;
        spec.timeoutMs = 120000;
        Net::NetRequest req(spec);
        QEventLoop loop;
        QObject::connect(&req, &Task::finished, [&](bool) { loop.quit(); });
        QTimer::singleShot(180000, &loop, &QEventLoop::quit);
        req.start();
        loop.exec();
        if (!req.succeeded()) {
            if (error) *error = QStringLiteral("NeoForge client download failed: %1").arg(req.failReason());
            return false;
        }
    }
    const QByteArray versionJson =
        FS::readZipEntry(clientPath, QStringLiteral("version.json"));
    if (versionJson.isEmpty()) {
        if (error) *error = QStringLiteral("version.json not found in NeoForge client jar");
        return false;
    }
    const QJsonObject obj = Json::parseObject(versionJson, error);
    if (obj.isEmpty()) return false;
    if (patchJsonOut) *patchJsonOut = versionJson;
    return true;
}

bool LoaderMeta::liteLoaderPatch(const QString& mcVersion, QString* error) {
    // LiteLoader publishes a channel JSON; its repo has been unstable historically.
    const QByteArray bytes = cachedGet(
        QStringLiteral("http://repo.liteloader.com/versions/versions.json"), error);
    if (bytes.isEmpty()) {
        if (error) *error = QStringLiteral("LiteLoader metadata unavailable");
        return false;
    }
    return true;
}

}  // namespace OpenBlock::ModPlatform
