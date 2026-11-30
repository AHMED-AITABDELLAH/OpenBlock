// skin/LocalSkinServer.h — minimal Yggdrasil-compatible skin server for OFFLINE
// accounts: serves per-UUID skin/cape textures from the launcher's skins dir so
// authlib-injector can apply custom skins in singleplayer/LAN play.
#pragma once

#include "../core/Task.h"

#include <QTcpServer>
#include <QHash>
#include <QTimer>

namespace OpenBlock::Skin {

/// Local HTTP server exposing:
///   GET  /                                -> API root metadata (Yggdrasil shape)
///   GET  /api/user/profile/<uuid>         -> profile with base64 texture property
///   GET  /textures/<hash>                 -> the PNG skin/cape bytes
/// Optionally downloads+starts authlib-injector (never bundled; fetched at runtime
/// from its GitHub releases, SHA-256 recorded in cache).
class LocalSkinServer : public QObject {
    Q_OBJECT
   public:
    explicit LocalSkinServer(QObject* parent = nullptr);
    ~LocalSkinServer() override;

    /// Start listening on a port (0 = auto). Returns the bound port (0 on failure).
    quint16 start(quint16 port = 0);
    void stop();
    quint16 port() const { return m_port; }
    bool isRunning() const { return m_port != 0; }

    /// Register a skin for an offline UUID (PNG file; classic or slim model).
    void setSkin(const QString& uuid, const QString& pngPath, bool slim);
    void clearSkin(const QString& uuid);
    bool hasSkin(const QString& uuid) const;

    /// authlib-injector management: path of the cached agent jar (empty = missing).
    static QString agentJarPath();
    /// Task that downloads authlib-injector from GitHub releases into the cache.
    static TaskPtr fetchAgentJarTask();
    /// Full JVM -javaagent argument for a launch (empty when not installed/enabled).
    static QString javaAgentArgument(const QString& serverUrl);

   private Q_SLOTS:
    void onNewConnection();

   private:
    void handleSocket(class QTcpSocket* socket);
    QByteArray buildResponse(const QString& path);
    QByteArray profileJson(const QString& uuid);

    QTcpServer* m_server = nullptr;
    quint16 m_port = 0;
    struct SkinEntry {
        QString pngPath;
        QString textureHash;  // sha1 of the PNG (path key under /textures/)
        bool slim = false;
    };
    QHash<QString, SkinEntry> m_skins;  // uuid -> entry
};

}  // namespace OpenBlock::Skin
