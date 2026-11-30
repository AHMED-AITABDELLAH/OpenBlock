// tests/accounts/SkinServerTest.cpp — the local Yggdrasil skin server: register a
// skin, query the profile endpoint over real HTTP, verify the base64 texture
// property decodes to the documented shape, and fetch the texture bytes back.
#include <QtTest/QtTest>

#include "core/FileSystem.h"
#include "core/Crypto.h"
#include "core/Json.h"
#include "core/Paths.h"
#include "skin/LocalSkinServer.h"

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTemporaryDir>
#include <QTimer>

using namespace OpenBlock;
using namespace OpenBlock::Skin;

class SkinServerTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

    QByteArray httpGet(const QString& url) {
        QNetworkAccessManager nam;
        QNetworkRequest req{QUrl(url)};
        auto* reply = nam.get(req);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        const QByteArray data = reply->readAll();
        reply->deleteLater();
        return data;
    }

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void skinServerServesProfileAndTexture() {
        LocalSkinServer server;
        const quint16 port = server.start(0);
        QVERIFY(port != 0);
        QVERIFY(server.isRunning());

        // A minimal valid PNG (1x1 pixel, known bytes).
        const QByteArray png = QByteArray::fromHex(
            "89504e470d0a1a0a0000000d49484452000000010000000108060000001f15c4890000000d"
            "4944415478da63fcffff3f030005fe02fea72d3e4d0000000049454e44ae426082");
        const QString skinPath = m_dir.filePath("steve-skin.png");
        QVERIFY(FS::atomicWrite(skinPath, png));

        const QString uuid = Crypto::offlineUuid("Steve_Test");
        server.setSkin(uuid, skinPath, false);
        QVERIFY(server.hasSkin(uuid));

        // Profile endpoint returns the texture property (base64) per Yggdrasil.
        const QByteArray profile = httpGet(
            QStringLiteral("http://127.0.0.1:%1/api/user/profile/%2").arg(port).arg(uuid));
        QVERIFY(!profile.isEmpty());
        const QJsonObject obj = Json::parseObject(profile);
        QCOMPARE(obj.value(u"id").toString(), uuid);
        const QJsonArray properties = obj.value(u"properties").toArray();
        QCOMPARE(properties.size(), 1);
        const QJsonObject prop = properties.first().toObject();
        QCOMPARE(prop.value(u"name").toString(), QStringLiteral("textures"));
        const QByteArray decoded =
            QByteArray::fromBase64(prop.value(u"value").toString().toLatin1());
        const QJsonObject textures = Json::parseObject(decoded);
        QCOMPARE(textures.value(u"profileId").toString(), uuid);
        const QString skinUrl =
            Json::getString(Json::getObject(Json::getObject(textures, "textures"), "SKIN"),
                            "url");
        QVERIFY(skinUrl.contains(QStringLiteral("/textures/")));

        // Texture bytes served back: sha1 matches the stored file.
        const QByteArray served = httpGet(skinUrl);
        QCOMPARE(served, png);
        QCOMPARE(FS::sha1Bytes(served),
                 FS::sha1(skinPath));

        // Metadata says classic (not slim).
        const QJsonObject metadata =
            Json::getObject(Json::getObject(Json::getObject(textures, "textures"), "SKIN"),
                            "metadata");
        QCOMPARE(Json::getString(metadata, "model"), QStringLiteral("classic"));

        // Unknown uuid → empty properties (default skin fallback).
        const QByteArray empty =
            httpGet(QStringLiteral("http://127.0.0.1:%1/api/user/profile/%2")
                        .arg(port)
                        .arg(Crypto::offlineUuid("Nobody")));
        const QJsonObject emptyObj = Json::parseObject(empty);
        QCOMPARE(emptyObj.value(u"properties").toArray().size(), 0);

        // Root metadata endpoint (authlib-injector bootstrap).
        const QByteArray root = httpGet(QStringLiteral("http://127.0.0.1:%1/").arg(port));
        QVERIFY(root.contains(QStringLiteral("yggdrasilAuthServer").toUtf8()));

        server.clearSkin(uuid);
        QVERIFY(!server.hasSkin(uuid));
        server.stop();
        QVERIFY(!server.isRunning());
    }

    void javaAgentArgument() {
        // Without the agent jar cached, the argument is empty (never fake paths).
        QVERIFY(LocalSkinServer::javaAgentArgument(QStringLiteral("http://127.0.0.1:8080"))
                    .isEmpty());
    }
};

QTEST_MAIN(SkinServerTest)
#include "SkinServerTest.moc"
