// skin/LocalSkinServer.cpp
#include "LocalSkinServer.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Logging.h"
#include "../core/Paths.h"
#include "../net/Net.h"

#include <QTcpSocket>
#include <QUrl>

namespace OpenBlock::Skin {

namespace {

QByteArray httpResponse(int status, const QString& statusText, const QByteArray& contentType,
                        const QByteArray& body) {
    QByteArray out;
    out += QStringLiteral("HTTP/1.1 %1 %2\r\n").arg(status).arg(statusText).toUtf8();
    out += "Content-Type: " + contentType + "\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    out += "Connection: close\r\n\r\n";
    out += body;
    return out;
}

}  // namespace

LocalSkinServer::LocalSkinServer(QObject* parent) : QObject(parent) {
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &LocalSkinServer::onNewConnection);
}

LocalSkinServer::~LocalSkinServer() { stop(); }

quint16 LocalSkinServer::start(quint16 port) {
    if (m_port != 0) return m_port;
    if (!m_server->listen(QHostAddress::LocalHost, port)) {
        OBLOG_WARN("skins", QStringLiteral("Local skin server failed to listen: %1")
                               .arg(m_server->errorString()));
        return 0;
    }
    m_port = m_server->serverPort();
    OBLOG_INFO("skins", QStringLiteral("Local skin server on http://127.0.0.1:%1").arg(m_port));
    return m_port;
}

void LocalSkinServer::stop() {
    if (m_server) m_server->close();
    m_port = 0;
}

void LocalSkinServer::setSkin(const QString& uuid, const QString& pngPath, bool slim) {
    SkinEntry entry;
    entry.pngPath = pngPath;
    entry.slim = slim;
    entry.textureHash = FS::sha1(pngPath);
    m_skins.insert(uuid, entry);
}

void LocalSkinServer::clearSkin(const QString& uuid) { m_skins.remove(uuid); }

bool LocalSkinServer::hasSkin(const QString& uuid) const { return m_skins.contains(uuid); }

void LocalSkinServer::onNewConnection() {
    while (QTcpSocket* socket = m_server->nextPendingConnection()) {
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { handleSocket(socket); });
        connect(socket, &QTcpSocket::disconnected, socket, &QTcpSocket::deleteLater);
    }
}

void LocalSkinServer::handleSocket(QTcpSocket* socket) {
    const QByteArray request = socket->readAll();
    const int lineEnd = request.indexOf("\r\n");
    if (lineEnd < 0) return;
    const QList<QByteArray> parts = request.left(lineEnd).split(' ');
    if (parts.size() < 2) return;
    const QString path = QUrl::fromPercentEncoding(parts[1]);

    QByteArray response;
    if (path == QStringLiteral("/") || path.isEmpty()) {
        // Yggdrasil API root metadata.
        const QByteArray body =
            QStringLiteral("{\"skinUploadDomain\":\"127.0.0.1:%1\",\"yggdrasilAuthServer\":"
                           "\"http://127.0.0.1:%1\"}")
                .arg(m_port)
                .toUtf8();
        response = httpResponse(200, QStringLiteral("OK"), "application/json; charset=utf-8",
                                body);
    } else if (path.startsWith(QStringLiteral("/api/user/profile/"))) {
        const QString uuid = path.mid(QStringLiteral("/api/user/profile/").size());
        response = httpResponse(200, QStringLiteral("OK"), "application/json; charset=utf-8",
                                profileJson(uuid));
    } else if (path.startsWith(QStringLiteral("/textures/"))) {
        const QString hash = path.mid(QStringLiteral("/textures/").size());
        // Find the skin file with this hash.
        for (auto it = m_skins.begin(); it != m_skins.end(); ++it) {
            if (it.value().textureHash == hash) {
                response = httpResponse(200, QStringLiteral("OK"), "image/png",
                                        FS::readBinaryFile(it.value().pngPath));
                break;
            }
        }
        if (response.isEmpty())
            response = httpResponse(404, QStringLiteral("Not Found"), "text/plain", "no texture");
    } else {
        response = httpResponse(404, QStringLiteral("Not Found"), "text/plain", "not found");
    }
    socket->write(response);
    socket->flush();
    QTimer::singleShot(50, socket, &QTcpSocket::disconnectFromHost);
}

QByteArray LocalSkinServer::profileJson(const QString& uuid) {
    const SkinEntry entry = m_skins.value(uuid);
    if (entry.pngPath.isEmpty() || !FS::isFile(entry.pngPath)) {
        // No custom skin: empty profile (game falls back to the default skin).
        return QStringLiteral("{\"id\":\"%1\",\"name\":\"%1\",\"properties\":[]}").arg(uuid).toUtf8();
    }
    // textures property: base64 of the texture JSON per the Yggdrasil schema.
    const QJsonObject textures{
        {QStringLiteral("timestamp"), qint64(QDateTime::currentMSecsSinceEpoch())},
        {QStringLiteral("profileId"), uuid},
        {QStringLiteral("profileName"), uuid},
        {QStringLiteral("textures"),
         QJsonObject{{QStringLiteral("SKIN"),
                      QJsonObject{{QStringLiteral("url"),
                                   QStringLiteral("http://127.0.0.1:%1/textures/%2")
                                       .arg(m_port)
                                       .arg(entry.textureHash)},
                                  {QStringLiteral("metadata"),
                                   QJsonObject{{QStringLiteral("model"),
                                                entry.slim ? QStringLiteral("slim")
                                                           : QStringLiteral("classic")}}}}}}}};
    const QByteArray texturesJson = QJsonDocument(textures).toJson(QJsonDocument::Compact);
    const QJsonObject profile{
        {QStringLiteral("id"), uuid},
        {QStringLiteral("name"), uuid},
        {QStringLiteral("properties"),
         QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("textures")},
                                {QStringLiteral("value"),
                                 QString::fromLatin1(texturesJson.toBase64())}}}}};
    return QJsonDocument(profile).toJson(QJsonDocument::Compact);
}

QString LocalSkinServer::agentJarPath() {
    const QString path =
        Paths::cacheDir() + QStringLiteral("/authlib-injector/authlib-injector.jar");
    return FS::isFile(path) ? path : QString();
}

TaskPtr LocalSkinServer::fetchAgentJarTask() {
    // authlib-injector releases: latest known-good pinned release (never bundled).
    const QString url =
        QStringLiteral("https://github.com/yushijinhun/authlib-injector/releases/download/"
                       "v1.2.5/authlib-injector-1.2.5.jar");
    const QString dest = Paths::cacheDir() + QStringLiteral("/authlib-injector/authlib-injector.jar");
    auto* job = new Net::NetJob(QStringLiteral("Fetch authlib-injector"), 1);
    Net::RequestSpec spec;
    spec.url = QUrl(url);
    spec.destPath = dest;
    spec.cacheMode = Net::CacheMode::NoCache;
    spec.maxRetries = 1;
    spec.timeoutMs = 60000;
    job->addRequest(spec);
    return TaskPtr(job);
}

QString LocalSkinServer::javaAgentArgument(const QString& serverUrl) {
    const QString jar = agentJarPath();
    if (jar.isEmpty()) return {};
    return QStringLiteral("-javaagent:%1=%2").arg(jar, serverUrl);
}

}  // namespace OpenBlock::Skin

#include "LocalSkinServer.moc"
