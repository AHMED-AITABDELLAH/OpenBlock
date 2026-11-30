// tests/net/NetTest.cpp — NetRequest/NetJob against a local HTTP server:
// caching (ETag/304), stale-on-error fallback, retries, mirrors, forced offline.
#include <QtTest/QtTest>

#include "net/Net.h"
#include "core/FileSystem.h"
#include "core/Paths.h"

#include <QEventLoop>
#include <QHash>
#include <QNetworkReply>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

using namespace OpenBlock;
using namespace OpenBlock::Net;

namespace {
/// Minimal HTTP/1.1 server for tests.
class TestHttpServer : public QObject {
   public:
    bool start() {
        m_server = new QTcpServer(this);
        connect(m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* sock = m_server->nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, this, [this, sock] { handle(sock); });
            }
        });
        return m_server->listen(QHostAddress::LocalHost) && port() > 0;
    }
    quint16 port() const { return m_server ? m_server->serverPort() : 0; }
    QUrl url(const QString& path) const {
        return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(port()).arg(path));
    }
    void setContent(const QString& path, const QByteArray& body, const QString& etag = {}) {
        Content c;
        c.body = body;
        c.etag = etag;
        m_content.insert(path, c);
    }
    int requestsFor(const QString& path) const { return m_requests.value(path, 0); }

   private:
    struct Content {
        QByteArray body;
        QString etag;
    };
    void handle(QTcpSocket* sock) {
        m_bufs[sock] += sock->readAll();
        if (!m_bufs[sock].contains("\r\n\r\n")) return;
        const QByteArray buf = m_bufs.take(sock);  // copy, not reference (entry removed)
        const QByteArray head = buf.left(buf.indexOf("\r\n\r\n"));
        const QList<QByteArray> lines = head.split('\n');
        const QString requestLine = QString::fromLatin1(lines.value(0));
        const QStringList parts = requestLine.split(u' ');
        const QString path = parts.value(1);
        m_requests[path] = m_requests.value(path, 0) + 1;
        QString ifNoneMatch;
        for (const QByteArray& line : lines) {
            const QString l = QString::fromLatin1(line).toLower();
            if (l.startsWith("if-none-match:"))
                ifNoneMatch = QString::fromLatin1(line).mid(14).trimmed();
        }
        if (!m_content.contains(path)) {
            sock->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n");
        } else if (!ifNoneMatch.isEmpty() && m_content[path].etag == ifNoneMatch) {
            sock->write("HTTP/1.1 304 Not Modified\r\n\r\n");
        } else {
            const QByteArray& body = m_content[path].body;
            QByteArray resp = "HTTP/1.1 200 OK\r\n";
            if (!m_content[path].etag.isEmpty())
                resp += "ETag: " + m_content[path].etag.toLatin1() + "\r\n";
            resp += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
            resp += "Content-Type: application/octet-stream\r\n\r\n";
            resp += body;
            sock->write(resp);
        }
        sock->flush();
        QTimer::singleShot(50, sock, &QTcpSocket::disconnectFromHost);
    }
    QTcpServer* m_server = nullptr;
    QHash<QString, Content> m_content;
    QHash<QString, int> m_requests;
    QHash<QTcpSocket*, QByteArray> m_bufs;
};
}  // namespace

class NetTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    TestHttpServer server;

    void runTask(Task* task, bool* ok, QString* reason = nullptr, int timeoutMs = 20000) {
        QEventLoop loop;
        QObject::connect(task, &Task::finished, this,
                         [&](bool success, const QString& r) {
                             if (ok) *ok = success;
                             if (reason) *reason = r;
                             qDebug() << "NETDBG task finished success=" << success << "reason=" << r;
                             loop.quit();
                         });
        QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);  // watchdog
        task->start();
        loop.exec();
    }

   private slots:
    void initTestCase() {
        Paths::initialize(m_dir.path());
        QVERIFY(server.start());
        server.setContent("/ok", "hello world");
        server.setContent("/json", R"({"a":1})", "W/\"v1\"");
        server.setContent("/wrong", "wrong content");
        server.setContent("/mirror-ok", "mirror content");
    }

    void simpleDownloadWithHash() {
        RequestSpec spec;
        spec.url = server.url("/ok");
        spec.destPath = m_dir.filePath("ok.bin");
        spec.hashMode = HashMode::Sha1;
        spec.expectedHash = FS::sha1Bytes("hello world");
        NetRequest req(spec);
        bool ok = false;
        runTask(&req, &ok);
        QVERIFY(ok);
        QCOMPARE(FS::readTextFile(spec.destPath), QStringLiteral("hello world"));
        QVERIFY(!req.servedFromCache());
    }

    void hashMismatchFails() {
        RequestSpec spec;
        spec.url = server.url("/ok");
        spec.hashMode = HashMode::Sha1;
        spec.expectedHash = FS::sha1Bytes("not this");
        spec.maxRetries = 0;
        NetRequest req(spec);
        bool ok = true;
        QString reason;
        runTask(&req, &ok, &reason);
        QVERIFY(!ok);
        QVERIFY(!reason.isEmpty());
    }

    void etagCacheFlow() {
        // First request caches the JSON.
        RequestSpec spec;
        spec.url = server.url("/json");
        NetRequest req1(spec);
        bool ok = false;
        runTask(&req1, &ok);
        QVERIFY(ok);

        // Second request: server must send 304 (only one new hit) and serve cache.
        const int hitsBefore = server.requestsFor("/json");
        NetRequest req2(spec);
        runTask(&req2, &ok);
        QVERIFY(ok);
        QVERIFY(req2.servedFromCache());
        QCOMPARE(server.requestsFor("/json"), hitsBefore + 1);
        QCOMPARE(req2.data(), QByteArray(R"({"a":1})"));
    }

    void staleFallbackWhenServerDown() {
        // Populate cache.
        RequestSpec spec;
        spec.url = server.url("/json");
        NetRequest warmup(spec);
        bool ok = false;
        runTask(&warmup, &ok);

        // Point at an unreachable port, same URL content semantics — but cache is
        // keyed by URL, so craft an entry for the dead URL first.
        RequestSpec dead;
        dead.url = QUrl(QStringLiteral("http://127.0.0.1:59999/dead"));
        dead.cacheMode = CacheMode::Default;
        // Seed the cache directly.
        metaCacheStore(dead.url, "cached body", {});
        NetRequest req(dead);
        QString reason;
        runTask(&req, &ok, &reason, 30000);
        QVERIFY(ok);
        QVERIFY(req.servedFromCache());
        QCOMPARE(req.data(), QByteArray("cached body"));
    }

    void mirrorFallback() {
        RequestSpec spec;
        spec.url = QUrl(QStringLiteral("http://127.0.0.1:59998/missing"));
        spec.mirrors << server.url("/mirror-ok").toString();
        spec.cacheMode = CacheMode::NoCache;
        spec.maxRetries = 0;
        NetRequest req(spec);
        bool ok = false;
        QString reason;
        runTask(&req, &ok, &reason, 30000);
        QVERIFY(ok);
        QCOMPARE(req.data(), QByteArray("mirror content"));
    }

    void forcedOfflineBlocksNetwork() {
        NetJob::setForcedOffline(true);
        // No cache for /ok-as-offline URL → must fail fast.
        RequestSpec spec;
        spec.url = server.url("/forced-offline");
        spec.cacheMode = CacheMode::Default;
        NetRequest req(spec);
        bool ok = true;
        QString reason;
        runTask(&req, &ok, &reason, 8000);
        QVERIFY(!ok);
        QVERIFY(reason.contains(QStringLiteral("offline"), Qt::CaseInsensitive));
        NetJob::setForcedOffline(false);

        // With a cached copy, forced offline still serves it.
        metaCacheStore(spec.url, "offline cache", {});
        NetRequest req2(spec);
        runTask(&req2, &ok);
        QVERIFY(ok);
        QCOMPARE(req2.data(), QByteArray("offline cache"));
    }

    void netJobParallelAndResults() {
        NetJob job("test-job", 4);
        for (int i = 0; i < 5; ++i) {
            RequestSpec spec;
            spec.url = server.url(QStringLiteral("/ok"));
            spec.cacheMode = CacheMode::NoCache;
            job.addRequest(spec);
        }
        bool ok = false;
        runTask(&job, &ok);
        QVERIFY(ok);
        for (int i = 0; i < 5; ++i) QCOMPARE(job.resultAt(i), QByteArray("hello world"));
    }

    void jsonCallbackRuns() {
        NetJob job("json-job", 1);
        int called = 0;
        RequestSpec spec;
        spec.url = server.url("/json");
        spec.cacheMode = CacheMode::NoCache;
        job.addJson(spec, [&](const QByteArray& data) {
            if (data.contains("\"a\"")) ++called;
        });
        bool ok = false;
        runTask(&job, &ok);
        QVERIFY(ok);
        QCOMPARE(called, 1);
    }

    void abortCancels() {
        RequestSpec spec;
        spec.url = server.url("/ok");
        NetRequest req(spec);
        QEventLoop loop;
        bool done = false;
        QObject::connect(&req, &Task::finished, [&](bool ok, const QString&) {
            done = true;
            QVERIFY(!ok);  // aborted → not success
            loop.quit();
        });
        req.start();
        req.abort();
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        QVERIFY(done);
    }
};

QTEST_MAIN(NetTest)
#include "NetTest.moc"
