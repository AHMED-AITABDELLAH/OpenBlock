// modplatform/ModrinthAPI.cpp
#include "ModrinthAPI.h"

#include "../core/Json.h"
#include "../net/Net.h"

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUrl>

namespace OpenBlock::ModPlatform {

QByteArray ModrinthAPI::get(const QString& path, QString* error) {
    Net::RequestSpec spec;
    spec.url = QUrl(base() + u'/' + path);
    spec.cacheMode = Net::CacheMode::Default;
    spec.maxRetries = 1;
    spec.timeoutMs = 20000;
    spec.headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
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

ModrinthSearchResult ModrinthAPI::parseSearch(const QJsonObject& obj) {
    ModrinthSearchResult r;
    r.projectId = Json::getString(obj, "project_id");
    r.slug = Json::getString(obj, "slug");
    r.title = Json::getString(obj, "title");
    r.description = Json::getString(obj, "description");
    r.downloads = Json::getInt(obj, "downloads");
    r.iconUrl = Json::getString(obj, "icon_url");
    r.dateModified = Json::getString(obj, "date_modified");
    for (const QJsonValue& c : Json::getArray(obj, "categories")) r.categories << c.toString();
    return r;
}

QList<ModrinthSearchResult> ModrinthAPI::search(const QString& query,
                                                const QStringList& facets, int limit,
                                                QString* error) {
    // Modrinth v2 search: separate URL params.
    // facets = [["categories:fabric"],["versions:1.20.4"],...]
    QJsonArray facetArr;
    for (const QString& f : facets) facetArr.append(QJsonArray{f});
    const QString facetsJson =
        QString::fromUtf8(QJsonDocument(facetArr).toJson(QJsonDocument::Compact));
    QString url = QStringLiteral("search?limit=%1").arg(limit);
    if (!query.isEmpty())
        url += QStringLiteral("&query=") +
               QString::fromUtf8(QUrl::toPercentEncoding(query));
    if (!facets.isEmpty())
        url += QStringLiteral("&facets=") +
               QString::fromUtf8(QUrl::toPercentEncoding(facetsJson));
    const QByteArray bytes = get(url, error);
    if (bytes.isEmpty()) return {};
    const QJsonObject root = Json::parseObject(bytes, error);
    QList<ModrinthSearchResult> out;
    for (const QJsonValue& v : Json::getArray(root, "hits")) {
        out.push_back(parseSearch(v.toObject()));
    }
    return out;
}

ModrinthVersion ModrinthAPI::parseVersion(const QJsonObject& obj) {
    ModrinthVersion v;
    v.versionId = Json::getString(obj, "id");
    v.versionNumber = Json::getString(obj, "version_number");
    v.projectId = Json::getString(obj, "project_id");
    v.versionType = Json::getString(obj, "version_type");
    for (const QJsonValue& g : Json::getArray(obj, "game_versions")) {
        v.gameVersions << g.toString();
    }
    if (!v.gameVersions.isEmpty()) v.gameVersion = v.gameVersions.first();
    for (const QJsonValue& l : Json::getArray(obj, "loaders")) v.loaders << l.toString();
    for (const QJsonValue& f : Json::getArray(obj, "files")) {
        const QJsonObject fo = f.toObject();
        ModrinthFile file;
        file.url = Json::getString(fo, "url");
        file.fileName = Json::getString(fo, "filename");
        file.sha1 = Json::getString(Json::getObject(fo, "hashes"), "sha1");
        file.sizeBytes = Json::getInt64(fo, "size");
        file.primary = Json::getBool(fo, "primary");
        v.files.push_back(file);
    }
    for (const QJsonValue& d : Json::getArray(obj, "dependencies")) {
        const QJsonObject dobj = d.toObject();
        ModrinthVersion::Dep dep;
        dep.projectId = Json::getString(dobj, "project_id");
        dep.versionId = Json::getString(dobj, "version_id");
        dep.required = Json::getString(dobj, "dependency_type") == QStringLiteral("required");
        if (!dep.projectId.isEmpty()) v.dependencies.push_back(dep);
    }
    return v;
}

QList<ModrinthVersion> ModrinthAPI::projectVersions(const QString& projectIdOrSlug,
                                                    const QString& loader,
                                                    const QString& gameVersion,
                                                    QString* error) {
    // Modrinth expects JSON-array params, e.g. game_versions=["1.20.4"].
    const auto enc = [](const QString& raw) {
        return QString::fromUtf8(QUrl::toPercentEncoding(raw));
    };
    QStringList query;
    if (!loader.isEmpty())
        query << QStringLiteral("loaders=") + enc(QStringLiteral("[\"%1\"]").arg(loader));
    if (!gameVersion.isEmpty())
        query << QStringLiteral("game_versions=") +
                     enc(QStringLiteral("[\"%1\"]").arg(gameVersion));
    QString path = QStringLiteral("project/%1/version").arg(projectIdOrSlug);
    if (!query.isEmpty()) path += u'?' + query.join(u'&');
    const QByteArray bytes = get(path, error);
    if (bytes.isEmpty()) return {};
    QList<ModrinthVersion> out;
    for (const QJsonValue& v : Json::parseArray(bytes, error)) {
        out.push_back(parseVersion(v.toObject()));
    }
    return out;
}

ModrinthVersion ModrinthAPI::versionBySha1(const QString& sha1, QString* error) {
    const QByteArray bytes =
        get(QStringLiteral("version_file/%1?algorithm=sha1").arg(sha1), error);
    if (bytes.isEmpty()) return {};
    return parseVersion(Json::parseObject(bytes, error));
}

ModrinthVersion ModrinthAPI::latestVersion(const QString& projectIdOrSlug,
                                           const QString& loader,
                                           const QString& gameVersion, QString* error) {
    const QList<ModrinthVersion> versions = projectVersions(projectIdOrSlug, loader,
                                                            gameVersion, error);
    for (const ModrinthVersion& v : versions) {
        if (!loader.isEmpty() && !v.loaders.contains(loader)) continue;
        return v;
    }
    return {};
}

QList<ModrinthVersion> ModrinthAPI::resolveDependencies(const ModrinthVersion& root,
                                                        const QString& loader,
                                                        const QString& gameVersion,
                                                        QString* error) {
    QList<ModrinthVersion> out;
    QSet<QString> seen;
    seen.insert(root.versionId);
    QList<ModrinthVersion> queue{root};
    while (!queue.isEmpty()) {
        const ModrinthVersion current = queue.takeFirst();
        out.push_back(current);
        for (const ModrinthVersion::Dep& dep : current.dependencies) {
            if (!dep.required || seen.contains(dep.projectId)) continue;
            ModrinthVersion depVersion;
            if (!dep.versionId.isEmpty()) {
                const QByteArray bytes = get(QStringLiteral("version/%1").arg(dep.versionId),
                                             error);
                if (bytes.isEmpty()) continue;
                depVersion = parseVersion(Json::parseObject(bytes));
            } else {
                depVersion = latestVersion(dep.projectId, loader, gameVersion, error);
            }
            if (depVersion.versionId.isEmpty() || seen.contains(depVersion.versionId))
                continue;
            seen.insert(depVersion.versionId);
            queue.push_back(depVersion);
        }
    }
    return out;
}

}  // namespace OpenBlock::ModPlatform
