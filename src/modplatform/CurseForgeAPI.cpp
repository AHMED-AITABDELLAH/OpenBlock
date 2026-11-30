// modplatform/CurseForgeAPI.cpp
#include "CurseForgeAPI.h"

#include "../accounts/Keychain.h"
#include "../core/Json.h"
#include "../net/Net.h"

#include <QEventLoop>
#include <QTimer>
#include <QUrl>

namespace OpenBlock::ModPlatform {

bool CurseForgeAPI::setApiKey(const QString& key) {
    return Accounts::Keychain::store(QStringLiteral("cf-api-key"), key);
}

QString CurseForgeAPI::apiKey() {
    return Accounts::Keychain::read(QStringLiteral("cf-api-key"));
}

QByteArray CurseForgeAPI::get(const QString& path, QString* error) {
    const QString key = apiKey();
    if (key.isEmpty()) {
        if (error)
            *error = QStringLiteral("No CurseForge API key configured (Settings → APIs)");
        return {};
    }
    Net::RequestSpec spec;
    spec.url = QUrl(base() + u'/' + path);
    spec.cacheMode = Net::CacheMode::Default;
    spec.maxRetries = 1;
    spec.headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
    spec.headers.insert(QStringLiteral("x-api-key"), key);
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

QList<CurseForgeSearchResult> CurseForgeAPI::search(const QString& query, int classId,
                                                    const QString& gameVersion,
                                                    QString* error) {
    QString path = QStringLiteral("mods/search?gameId=432&searchFilter=%1")
                       .arg(QString::fromUtf8(QUrl::toPercentEncoding(query)));
    if (classId > 0) path += QStringLiteral("&classId=%1").arg(classId);
    if (!gameVersion.isEmpty())
        path += QStringLiteral("&gameVersion=%1").arg(gameVersion);
    const QByteArray bytes = get(path, error);
    if (bytes.isEmpty()) return {};
    QList<CurseForgeSearchResult> out;
    for (const QJsonValue& v : Json::getArray(Json::parseObject(bytes, error), "data")) {
        const QJsonObject o = v.toObject();
        CurseForgeSearchResult r;
        r.projectId = Json::getInt(o, "id");
        r.name = Json::getString(o, "name");
        r.slug = Json::getString(o, "slug");
        r.summary = Json::getString(o, "summary");
        r.downloads = Json::getInt(o, "downloadCount");
        r.dateModified = Json::getString(o, "dateModified");
        out.push_back(r);
    }
    return out;
}

QList<CurseForgeFile> CurseForgeAPI::projectFiles(int projectId,
                                                  const QString& gameVersion,
                                                  QString* error) {
    QString path = QStringLiteral("mods/%1/files").arg(projectId);
    if (!gameVersion.isEmpty())
        path += QStringLiteral("?gameVersion=%1").arg(gameVersion);
    const QByteArray bytes = get(path, error);
    if (bytes.isEmpty()) return {};
    QList<CurseForgeFile> out;
    for (const QJsonValue& v : Json::getArray(Json::parseObject(bytes, error), "data")) {
        const QJsonObject o = v.toObject();
        CurseForgeFile f;
        f.fileId = Json::getInt(o, "id");
        f.fileName = Json::getString(o, "fileName");
        f.downloadUrl = Json::getString(o, "downloadUrl");
        f.sha1 = Json::getString(Json::getObject(o, "hashes"), "value");
        f.sizeBytes = Json::getInt64(o, "fileLength");
        f.releaseType = Json::getString(o, "releaseType");
        out.push_back(f);
    }
    return out;
}

CurseForgeFile CurseForgeAPI::fileInfo(int projectId, int fileId, QString* error) {
    const QByteArray bytes =
        get(QStringLiteral("mods/%1/files/%2").arg(projectId).arg(fileId), error);
    if (bytes.isEmpty()) return {};
    const QJsonObject o =
        Json::getObject(Json::parseObject(bytes, error), "data");
    CurseForgeFile f;
    f.fileId = Json::getInt(o, "id");
    f.fileName = Json::getString(o, "fileName");
    f.downloadUrl = Json::getString(o, "downloadUrl");
    f.sizeBytes = Json::getInt64(o, "fileLength");
    f.releaseType = Json::getString(o, "releaseType");
    return f;
}

}  // namespace OpenBlock::ModPlatform
