// accounts/MSAClient.cpp
#include "MSAClient.h"

#include "../core/Json.h"
#include "../net/Net.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace OpenBlock::Accounts {

QString g_msaClientId;

void setMsaClientId(const QString& id) { g_msaClientId = id; }

namespace {

/// POST form-encoded data, return the parsed JSON response.
QJsonObject postForm(const QString& url, const QMap<QString, QString>& fields,
                     QString* errorOut, int timeoutMs = 30000) {
    QByteArray body;
    bool first = true;
    for (auto it = fields.begin(); it != fields.end(); ++it) {
        if (!first) body += '&';
        first = false;
        body += QUrl::toPercentEncoding(it.key()) + '=' + QUrl::toPercentEncoding(it.value());
    }
    Net::RequestSpec spec;
    spec.url = QUrl(url);
    spec.cacheMode = Net::CacheMode::NoCache;
    spec.maxRetries = 0;
    spec.timeoutMs = timeoutMs;
    spec.headers.insert(QStringLiteral("Content-Type"),
                        QStringLiteral("application/x-www-form-urlencoded"));
    spec.headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
    // POST via NetRequest: the layer is GET-only, so use the raw access manager.
    QNetworkRequest req(spec.url);
    req.setTransferTimeout(timeoutMs);
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  QStringLiteral("application/x-www-form-urlencoded"));
    req.setHeader(QNetworkRequest::UserAgentHeader, Net::NetJob::globalUserAgent());
    for (auto it = spec.headers.begin(); it != spec.headers.end(); ++it)
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    auto* reply = Net::NetJob::accessManager()->post(req, body);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(timeoutMs + 5000, &loop, &QEventLoop::quit);
    loop.exec();
    const QByteArray data = reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    reply->deleteLater();
    if (status == 0) {
        if (errorOut) *errorOut = QStringLiteral("Network unreachable");
        return {};
    }
    const QJsonObject obj = Json::parseObject(data, errorOut);
    return obj;
}

QJsonObject postJson(const QString& url, const QByteArray& jsonBody, const QString& bearer,
                     QString* errorOut) {
    Net::RequestSpec spec;
    spec.url = QUrl(url);
    spec.cacheMode = Net::CacheMode::NoCache;
    spec.maxRetries = 0;
    spec.timeoutMs = 30000;
    spec.headers.insert(QStringLiteral("Content-Type"), QStringLiteral("application/json"));
    spec.headers.insert(QStringLiteral("Accept"), QStringLiteral("application/json"));
    if (!bearer.isEmpty())
        spec.headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer ") + bearer);
    QNetworkRequest req(spec.url);
    req.setTransferTimeout(30000);
    for (auto it = spec.headers.begin(); it != spec.headers.end(); ++it)
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    auto* reply = Net::NetJob::accessManager()->post(req, jsonBody);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(35000, &loop, &QEventLoop::quit);
    loop.exec();
    const QByteArray data = reply->readAll();
    reply->deleteLater();
    return Json::parseObject(data, errorOut);
}

}  // namespace

QString MSAClient::clientId() {
    // A deployment registers its own Azure application id (Settings → Accounts).
    return g_msaClientId.isEmpty()
               ? QStringLiteral("00000000-0000-0000-0000-000000000000")
               : g_msaClientId;
}

MSAClient::DeviceCodeStart MSAClient::startDeviceCodeFlow() {
    DeviceCodeStart out;
    QString err;
    const QJsonObject obj = postForm(
        QStringLiteral("https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode"),
        {{QStringLiteral("client_id"), clientId()},
         {QStringLiteral("scope"),
          QStringLiteral("XboxLive.signin offline_access")},
         {QStringLiteral("response_mode"), QStringLiteral("json")}},
        &err);
    if (obj.isEmpty()) {
        out.error = err;
        return out;
    }
    if (obj.contains(QStringLiteral("error"))) {
        out.error = Json::getString(obj, "error_description", Json::getString(obj, "error"));
        return out;
    }
    out.deviceCode = Json::getString(obj, "device_code");
    out.userCode = Json::getString(obj, "user_code");
    out.verificationUri = Json::getString(obj, "verification_uri");
    out.expiresIn = Json::getInt(obj, "expires_in");
    out.interval = qMax(2, Json::getInt(obj, "interval", 5));
    out.ok = !out.deviceCode.isEmpty();
    return out;
}

MSAClient::PollResult MSAClient::pollDeviceCode(const QString& deviceCode,
                                                QString* accessTokenOut,
                                                QString* refreshTokenOut, QString* errorOut) {
    QString err;
    const QJsonObject obj = postForm(
        QStringLiteral("https://login.microsoftonline.com/consumers/oauth2/v2.0/token"),
        {{QStringLiteral("client_id"), clientId()},
         {QStringLiteral("device_code"), deviceCode},
         {QStringLiteral("grant_type"), QStringLiteral("urn:ietf:params:oauth:grant-type:device_code")}},
        &err);
    if (obj.isEmpty()) {
        if (errorOut) *errorOut = err;
        return PollResult::Error;
    }
    const QString error = Json::getString(obj, "error");
    if (error == QStringLiteral("authorization_pending")) return PollResult::Pending;
    if (error == QStringLiteral("slow_down")) return PollResult::SlowDown;
    if (!error.isEmpty()) {
        if (errorOut) *errorOut = Json::getString(obj, "error_description", error);
        return PollResult::Error;
    }
    if (accessTokenOut) *accessTokenOut = Json::getString(obj, "access_token");
    if (refreshTokenOut) *refreshTokenOut = Json::getString(obj, "refresh_token");
    return PollResult::Done;
}

QString MSAClient::xblToken(const QString& msAccessToken, QString* errorOut) {
    // {"Properties":{"AuthMethod":"RPS","SiteName":"user.auth.xboxlive.com",
    //  "RpsTicket":"d=<t>"},"RpsTicket":"d=<t>","Endpoint":".../user/authenticate"}
    QByteArray json;
    json += "{\"Properties\":{\"AuthMethod\":\"RPS\",\"SiteName\":\"user.auth.xboxlive.com\","
            "\"RpsTicket\":\"d=";
    json += QUrl::toPercentEncoding(msAccessToken).isEmpty() ? msAccessToken.toUtf8()
                                                             : msAccessToken.toUtf8();
    json += "\"},\"RpsTicket\":\"d=";
    json += msAccessToken.toUtf8();
    json += "\",\"Endpoint\":\"https://user.auth.xboxlive.com/user/authenticate\"}";
    const QJsonObject obj = postJson(QStringLiteral("https://user.auth.xboxlive.com/"
                                                   "user/authenticate"),
                                     json, QString(), errorOut);
    const QString token = Json::getString(obj, "Token");
    if (token.isEmpty() && errorOut)
        *errorOut = QStringLiteral("XBL response missing token");
    return token;
}

QString MSAClient::xstsToken(const QString& xblToken, QString* userHashOut, QString* errorOut) {
    QByteArray json;
    json += "{\"Properties\":{\"SandboxId\":\"RETAIL\","
            "\"UserTokens\":[\"";
    json += xblToken.toUtf8();
    json += "\"]},\"RpsTicket\":false,\"Endpoint\":\"https://xsts.auth.xboxlive.com/"
            "xsts/authorize\"}";
    const QJsonObject obj = postJson(QStringLiteral("https://xsts.auth.xboxlive.com/"
                                                   "xsts/authorize"),
                                     json, QString(), errorOut);
    const QString token = Json::getString(obj, "Token");
    if (token.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("XSTS denied (XErr %1)").arg(Json::getInt64(obj, "XErr"));
        return {};
    }
    const QJsonObject displayClaims = Json::getObject(obj, "DisplayClaims");
    const QJsonArray xui = displayClaims.value(u"xui").toArray();
    if (!xui.isEmpty()) {
        const QString uhs = Json::getString(xui.first().toObject(), "uhs");
        if (userHashOut) *userHashOut = uhs;
    }
    return token;
}

QString MSAClient::minecraftAccessToken(const QString& xstsToken, const QString& userHash,
                                        QString* errorOut) {
    QByteArray json;
    json += "{\"identityToken\":\"XBL3.0 x=";
    json += userHash.toUtf8();
    json += ';';
    json += xstsToken.toUtf8();
    json += "\"}";
    const QJsonObject obj = postJson(
        QStringLiteral("https://api.minecraftservices.com/authentication/login_with_xbox"),
        json, QString(), errorOut);
    const QString token = Json::getString(obj, "access_token");
    if (token.isEmpty() && errorOut) *errorOut = QStringLiteral("Minecraft auth failed");
    return token;
}

MSAClient::McProfile MSAClient::profile(const QString& mcAccessToken, QString* errorOut) {
    Net::RequestSpec spec;
    spec.url = QUrl(QStringLiteral(
        "https://api.minecraftservices.com/minecraft/profile"));
    spec.cacheMode = Net::CacheMode::NoCache;
    spec.maxRetries = 0;
    spec.headers.insert(QStringLiteral("Authorization"),
                        QStringLiteral("Bearer ") + mcAccessToken);
    Net::NetRequest req(spec);
    QEventLoop loop;
    QObject::connect(&req, &Task::finished, [&](bool) { loop.quit(); });
    QTimer::singleShot(30000, &loop, &QEventLoop::quit);
    req.start();
    loop.exec();
    McProfile out;
    if (!req.succeeded()) {
        if (errorOut) *errorOut = req.failReason();
        return out;
    }
    const QJsonObject obj = Json::parseObject(req.data(), errorOut);
    out.uuid = Json::getString(obj, "id");
    out.name = Json::getString(obj, "name");
    out.ok = !out.uuid.isEmpty() && !out.name.isEmpty();
    return out;
}

bool MSAClient::refresh(const QString& refreshToken, QString* accessTokenOut,
                        QString* newRefreshTokenOut, QString* errorOut) {
    QString err;
    const QJsonObject obj = postForm(
        QStringLiteral("https://login.microsoftonline.com/consumers/oauth2/v2.0/token"),
        {{QStringLiteral("client_id"), clientId()},
         {QStringLiteral("refresh_token"), refreshToken},
         {QStringLiteral("grant_type"), QStringLiteral("refresh_token")}},
        &err);
    if (obj.isEmpty() || obj.contains(QStringLiteral("error"))) {
        if (errorOut)
            *errorOut = err.isEmpty()
                            ? Json::getString(obj, "error_description", QStringLiteral("refresh denied"))
                            : err;
        return false;
    }
    if (accessTokenOut) *accessTokenOut = Json::getString(obj, "access_token");
    if (newRefreshTokenOut) *newRefreshTokenOut = Json::getString(obj, "refresh_token");
    return true;
}

Account MSAClient::accountFromTokens(const QString& mcAccessToken,
                                     const QString& msRefreshToken) {
    QString err;
    const McProfile p = profile(mcAccessToken, &err);
    Account a;
    if (!p.ok) return a;
    a.type = AccountType::Microsoft;
    a.name = p.name;
    a.uuid = p.uuid;
    a.accessToken = mcAccessToken;
    a.userType = QStringLiteral("msa");
    a.refreshToken = msRefreshToken;
    a.accessTokenExpiry = QDateTime::currentDateTimeUtc().addSecs(86400);
    return a;
}

}  // namespace OpenBlock::Accounts
