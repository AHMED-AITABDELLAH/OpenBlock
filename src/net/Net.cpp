// net/Net.cpp
#include "Net.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTimer>

#include "AppConfig.h"
#include "core/FileSystem.h"
#include "core/Json.h"
#include "core/Settings.h"
#include "core/Json.h"
#include "core/Settings.h"
#include "core/Paths.h"

Q_LOGGING_CATEGORY(netLog, "openblock.net", QtInfoMsg)

namespace OpenBlock::Net {

namespace {
QString defaultUserAgent() {
    return QString::fromUtf8(Defaults::kUserAgentBase) + QStringLiteral("/") +
           QString::fromUtf8(OPENBLOCK_VERSION) + QStringLiteral(" (+https://github.com/") +
           QString::fromUtf8(OPENBLOCK_UPDATES_REPO) + QStringLiteral(")");
}
}  // namespace

QString NetJob::s_userAgent = defaultUserAgent();
bool NetJob::s_forcedOffline = false;
int NetJob::s_defaultTimeout = 20000;
int NetJob::s_defaultRetries = 2;

// ------------------------------------------------------------ meta cache ----
namespace {

struct CacheIndexEntry {
    QString etag;
    QString lastModified;
    QString file;     // file name inside metaCacheDir
    qint64 mtime = 0;
};

QString cacheIndexPath() { return Paths::metaCacheDir() + QStringLiteral("/index.json"); }

QHash<QString, CacheIndexEntry> loadCacheIndex() {
    QHash<QString, CacheIndexEntry> map;
    const QByteArray raw = FS::readBinaryFile(cacheIndexPath());
    if (raw.isEmpty()) return map;
    const QJsonObject root = Json::parseObject(raw);
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        CacheIndexEntry e;
        e.etag = Json::getString(o, "etag");
        e.lastModified = Json::getString(o, "lastModified");
        e.file = Json::getString(o, "file");
        e.mtime = Json::getInt64(o, "mtime");
        map.insert(it.key(), e);
    }
    return map;
}

void saveCacheIndex(const QHash<QString, CacheIndexEntry>& map) {
    QJsonObject root;
    for (auto it = map.begin(); it != map.end(); ++it) {
        QJsonObject o;
        o.insert(u"etag", it.value().etag);
        o.insert(u"lastModified", it.value().lastModified);
        o.insert(u"file", it.value().file);
        o.insert(u"mtime", it.value().mtime);
        root.insert(it.key(), o);
    }
    FS::atomicWrite(cacheIndexPath(), QJsonDocument(root).toJson(QJsonDocument::Indented));
}

QString cacheKeyForUrl(const QUrl& url) { return FS::sha1Bytes(url.toString().toUtf8()); }

}  // namespace

namespace {
QMutex g_cacheIndexMutex;
QHash<QString, CacheIndexEntry> g_cacheIndex;
bool g_cacheIndexLoaded = false;

void ensureCacheIndexLoaded() {
    if (!g_cacheIndexLoaded) {
        g_cacheIndex = loadCacheIndex();
        g_cacheIndexLoaded = true;
    }
}
}  // namespace

bool metaCacheLookup(const QUrl& url, QByteArray* outBytes, QString* outEtag) {
    QMutexLocker lock(&g_cacheIndexMutex);
    ensureCacheIndexLoaded();
    const QString key = cacheKeyForUrl(url);
    if (!g_cacheIndex.contains(key)) return false;
    const CacheIndexEntry e = g_cacheIndex.value(key);
    const QString path = Paths::metaCacheDir() + u'/' + e.file;
    if (!FS::isFile(path)) return false;
    if (outBytes) *outBytes = FS::readBinaryFile(path);
    if (outEtag) *outEtag = e.etag;
    return true;
}

void metaCacheStore(const QUrl& url, const QByteArray& bytes, const QString& etag) {
    const QString key = cacheKeyForUrl(url);
    const QString file = key + QStringLiteral(".cache");
    if (!FS::atomicWrite(Paths::metaCacheDir() + u'/' + file, bytes)) return;
    QMutexLocker lock(&g_cacheIndexMutex);
    ensureCacheIndexLoaded();
    CacheIndexEntry e;
    e.etag = etag;
    e.file = file;
    e.mtime = QDateTime::currentSecsSinceEpoch();
    g_cacheIndex.insert(key, e);
    saveCacheIndex(g_cacheIndex);
}

// ------------------------------------------------------------ NetRequest ----
NetRequest::NetRequest(RequestSpec spec, QObject* parent) : Task(parent), m_spec(std::move(spec)) {
    if (m_spec.timeoutMs <= 0) m_spec.timeoutMs = NetJob::s_defaultTimeout;
    if (m_spec.maxRetries < 0) m_spec.maxRetries = NetJob::s_defaultRetries;
    setStatusText(QStringLiteral("GET %1").arg(m_spec.url.toString()));
}

void NetRequest::start() {
    if (state() != TaskState::Created) return;
    m_state = TaskState::Running;
    Q_EMIT started();

    // Forced offline / cache-only: serve stale cache if present.
    if (NetJob::isForcedOffline() || m_spec.cacheMode == CacheMode::ForceCache) {
        if (checkCacheForStaleFallback()) return;
        fail(NetJob::isForcedOffline() ? QStringLiteral("Forced offline mode: no cached copy of %1")
                                   .arg(m_spec.url.toString())
                             : QStringLiteral("No cached copy of %1").arg(m_spec.url.toString()));
        return;
    }

    m_urlIndex = 0;
    m_attemptInUrl = 0;
    beginAttempt(m_spec.url, m_spec.useEtag);
}

bool NetRequest::checkCacheForStaleFallback() {
    QByteArray cached;
    if (!metaCacheLookup(m_spec.url, &cached, nullptr)) return false;
    // When the request carries an expected hash, a stale copy is only acceptable
    // if it still matches the expectation (corrupt upstream must not win).
    if (m_spec.hashMode != HashMode::None && !m_spec.expectedHash.isEmpty()) {
        QString actual;
        switch (m_spec.hashMode) {
            case HashMode::Sha1: actual = FS::sha1Bytes(cached); break;
            case HashMode::Sha256: actual = FS::sha256Bytes(cached); break;
            case HashMode::Md5: actual = FS::md5Bytes(cached); break;
            case HashMode::None: break;
        }
        if (QString::compare(actual, m_spec.expectedHash, Qt::CaseInsensitive) != 0) {
            emitLog(QStringLiteral("[cache] stale copy of %1 fails hash validation — not used")
                        .arg(m_spec.url.toString()));
            return false;
        }
    }
    m_data = cached;
    m_fromCache = true;
    emitLog(QStringLiteral("[cache] serving stale %1").arg(m_spec.url.toString()));
    // Still write the destination file if requested (offline launches need it).
    if (!m_spec.destPath.isEmpty() && !FS::atomicWrite(m_spec.destPath, cached)) {
        fail(QStringLiteral("Cannot write %1").arg(m_spec.destPath));
        return true;
    }
    setProgress(qint64(cached.size()), qint64(cached.size()));
    succeed();
    return true;
}

void NetRequest::abort() {
    m_aborting = true;
    Task::abort();
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    if (m_backoffTimer) {
        m_backoffTimer->stop();
        m_backoffTimer->deleteLater();
        m_backoffTimer = nullptr;
    }
    if (state() == TaskState::Running) fail(QStringLiteral("Aborted"));
}

void NetRequest::tryNextUrl() {
    ++m_urlIndex;
    m_attemptInUrl = 0;
    const QStringList urls = QStringList{m_spec.url.toString()} + m_spec.mirrors;
    if (m_urlIndex < urls.size()) {
        emitLog(QStringLiteral("[net] trying mirror %1 for %2")
                    .arg(urls[m_urlIndex], m_spec.url.toString()));
        beginAttempt(QUrl(urls[m_urlIndex]), m_spec.useEtag);
        return;
    }
    // All URLs exhausted → stale cache fallback.
    if (checkCacheForStaleFallback()) return;
    fail(QStringLiteral("All endpoints failed for %1").arg(m_spec.url.toString()));
}

void NetRequest::scheduleRetry() {
    const qint64 delayMs = 2000 * (1 << qMin(m_attemptInUrl, 4)) +
                           qint64(QRandomGenerator::global()->bounded(500));
    emitLog(QStringLiteral("[net] retry %1/%2 for %3 in %4 ms")
                .arg(m_attemptInUrl + 1)
                .arg(m_spec.maxRetries + 1)
                .arg(m_spec.url.toString())
                .arg(delayMs));
    m_backoffTimer = new QTimer(this);
    m_backoffTimer->setSingleShot(true);
    connect(m_backoffTimer, &QTimer::timeout, this, [this] {
        if (isAborted()) return;
        m_backoffTimer = nullptr;
        beginAttempt(m_spec.url, m_spec.useEtag);
    });
    m_backoffTimer->start(int(delayMs));
}

void NetRequest::beginAttempt(const QUrl& url, bool conditional) {
    if (isAborted()) return;
    auto* nam = NetJob::accessManager();
    if (!nam) {
        fail(QStringLiteral("No network access manager"));
        return;
    }
    QNetworkRequest req(url);
    req.setTransferTimeout(m_spec.timeoutMs);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  m_spec.userAgentOverride.isEmpty() ? NetJob::globalUserAgent()
                                                     : m_spec.userAgentOverride);
    for (auto it = m_spec.headers.begin(); it != m_spec.headers.end(); ++it)
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());

    if (conditional && m_spec.useEtag) {
        QString etag;
        QByteArray cached;
        if (metaCacheLookup(m_spec.url, &cached, &etag) && !etag.isEmpty()) {
            req.setRawHeader("If-None-Match", etag.toUtf8());
        }
    }

    m_received = 0;

    m_reply = nam->get(req);
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 rec, qint64 tot) {
        m_received = rec;
        m_contentLength = tot;
        setProgress(rec, tot > 0 ? tot : (rec > 0 ? rec : 0));
    });
    connect(m_reply, &QNetworkReply::finished, this, &NetRequest::onReplyFinished);
}

void NetRequest::onReplyFinished() {
    if (!m_reply) return;
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;

    const int status =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString etag = QString::fromLatin1(reply->rawHeader("ETag"));
    const QByteArray body = reply->readAll();
    const QNetworkReply::NetworkError err = reply->error();
    reply->deleteLater();
    qDebug() << "NETDBG onReplyFinished" << reply->url() << "status" << status << "err" << int(err) << "bodyLen" << body.size();

    if (isAborted()) return;

    if (err != QNetworkReply::NoError && status != 304) {
        ++m_attemptInUrl;
        if (m_attemptInUrl <= m_spec.maxRetries) {
            scheduleRetry();
        } else {
            tryNextUrl();
        }
        return;
    }

    if (status == 304) {
        // Not modified: serve the cached copy.
        QByteArray cached;
        if (metaCacheLookup(m_spec.url, &cached, nullptr)) {
            m_data = cached;
            m_fromCache = true;
            validateAndFinish();
            return;
        }
        // Cache vanished: refetch without conditionals.
        beginAttempt(m_spec.url, false);
        return;
    }

    if (status != 200 && status != 206 && !(status == 0 && !body.isEmpty())) {
        ++m_attemptInUrl;
        if (m_attemptInUrl <= m_spec.maxRetries) {
            scheduleRetry();
        } else {
            tryNextUrl();
        }
        return;
    }

    m_data = body;
    m_fromCache = false;
    qDebug() << "NETDBG hash check mode" << int(m_spec.hashMode) << "expected" << m_spec.expectedHash << "actual" << (m_spec.hashMode == HashMode::Sha1 ? FS::sha1Bytes(body) : QString());

    // Hash validation (before writing anything).
    if (m_spec.hashMode != HashMode::None && !m_spec.expectedHash.isEmpty()) {
        QString actual;
        switch (m_spec.hashMode) {
            case HashMode::Sha1: actual = FS::sha1Bytes(body); break;
            case HashMode::Sha256: actual = FS::sha256Bytes(body); break;
            case HashMode::Md5: actual = FS::md5Bytes(body); break;
            case HashMode::None: break;
        }
        if (QString::compare(actual, m_spec.expectedHash, Qt::CaseInsensitive) != 0) {
            emitLog(QStringLiteral("[net] hash mismatch for %1: got %2 want %3")
                        .arg(m_spec.url.toString(), actual, m_spec.expectedHash));
            ++m_attemptInUrl;
            if (m_attemptInUrl <= m_spec.maxRetries) {
                scheduleRetry();
            } else {
                tryNextUrl();
            }
            return;
        }
    }
    if (m_spec.expectedSize > 0 && qint64(body.size()) != m_spec.expectedSize) {
        emitLog(QStringLiteral("[net] size mismatch for %1: got %2 want %3")
                    .arg(m_spec.url.toString())
                    .arg(body.size())
                    .arg(m_spec.expectedSize));
        ++m_attemptInUrl;
        if (m_attemptInUrl <= m_spec.maxRetries) {
            scheduleRetry();
        } else {
            tryNextUrl();
        }
        return;
    }

    validateAndFinish(etag);
}

void NetRequest::validateAndFinish(const QString& etag) {
    // Write destination file if requested.
    if (!m_spec.destPath.isEmpty()) {
        QString err;
        if (!FS::atomicWrite(m_spec.destPath, m_data, &err)) {
            fail(QStringLiteral("Cannot write %1: %2").arg(m_spec.destPath, err));
            return;
        }
    }
    // Populate the meta cache (metadata-ish responses only; big artifacts use NoCache).
    if (m_spec.cacheMode != CacheMode::NoCache && !m_data.isEmpty()) {
        metaCacheStore(m_spec.url, m_data, etag);
    }
    setProgress(qint64(m_data.size()), qint64(m_data.size()));
    succeed();
}

void NetRequest::validateAndFinish() { validateAndFinish({}); }

// --------------------------------------------------------------- NetJob -----
NetJob::NetJob(const QString& jobName, int maxConcurrent, QObject* parent)
    : Task(parent), m_maxConcurrent(maxConcurrent > 0 ? maxConcurrent : 10) {
    setStatusText(jobName);
}

void NetJob::addRequest(const RequestSpec& spec) {
    m_specs.push_back({spec, nullptr});
    m_results.push_back({});
    m_fromCache.push_back(false);
}

void NetJob::addJson(const RequestSpec& spec, std::function<void(const QByteArray&)> onSuccess) {
    RequestSpec s = spec;
    s.cacheMode = spec.cacheMode;  // keep caller's choice
    m_specs.push_back({std::move(s), std::move(onSuccess)});
    m_results.push_back({});
    m_fromCache.push_back(false);
}

void NetJob::start() {
    if (state() != TaskState::Created) return;
    m_state = TaskState::Running;
    Q_EMIT started();
    if (m_specs.isEmpty()) {
        succeed();
        return;
    }
    setProgress(0, qint64(m_specs.size()));
    scheduleFirst();
}

void NetJob::scheduleFirst() {
    while (m_active.size() < m_maxConcurrent && m_doneCount + m_active.size() < m_specs.size()) {
        const int idx = m_doneCount + int(m_active.size());
        auto* req = new NetRequest(m_specs[idx].spec, this);
        req->setProperty("netjob_index", idx);
        connect(req, &Task::progressChanged, this, [this](qint64, qint64) {
            // Aggregate: done requests + fraction of active ones.
            const double total = double(m_specs.size());
            double frac = double(m_doneCount);
            for (const auto& a : m_active)
                if (a) frac += a->progressFraction();
            setProgress(qint64(frac * 1000.0), qint64(total * 1000.0));
        });
        connect(req, &Task::finished, this, &NetJob::onSubFinished);
        m_active.push_back(req);
        if (m_specs[idx].onSuccess) {
            connect(req, &Task::finished, this, [this, idx](bool success) {
                if (success && m_specs[idx].onSuccess) m_specs[idx].onSuccess(m_results[idx]);
            });
        }
        req->start();
    }
}

void NetJob::onSubFinished() {
    auto* req = qobject_cast<NetRequest*>(sender());
    for (int i = int(m_active.size()) - 1; i >= 0; --i)
        if (m_active[i].data() == req) m_active.removeAt(i);

    // Find the index of this request (pointer identity).
    int idx = -1;
    for (int i = 0; i < m_specs.size(); ++i) {
        // The NetRequest was constructed from m_specs[i]; recover index via property.
        const QVariant v = req->property("netjob_index");
        if (v.isValid()) {
            idx = v.toInt();
            break;
        }
    }
    if (req && idx >= 0) {
        m_results[idx] = req->data();
        m_fromCache[idx] = req->servedFromCache();
        if (!req->succeeded()) m_firstError = m_firstError.isEmpty() ? req->failReason()
                                                                     : m_firstError;
    }
    ++m_doneCount;
    setProgress(qint64(m_doneCount), qint64(m_specs.size()));
    if (m_doneCount >= m_specs.size()) {
        if (!m_firstError.isEmpty() && !isAborted())
            fail(m_firstError);
        else
            succeed();
    } else {
        scheduleFirst();  // start queued requests as slots free up
    }
}

void NetJob::abort() {
    Task::abort();
    for (const auto& a : m_active)
        if (a) a->abort();
}

QString NetJob::globalUserAgent() { return s_userAgent; }
void NetJob::setGlobalUserAgent(const QString& ua) { s_userAgent = ua; }
void NetJob::setForcedOffline(bool offline) { s_forcedOffline = offline; }
bool NetJob::isForcedOffline() { return s_forcedOffline; }

void NetJob::configureProxy(const QString& type, const QString& host, int port,
                            const QString& user, const QString& password) {
    QNetworkProxy proxy;
    if (type == u"http") {
        proxy.setType(QNetworkProxy::HttpProxy);
    } else if (type == u"socks5") {
        proxy.setType(QNetworkProxy::Socks5Proxy);
    } else {
        proxy.setType(QNetworkProxy::NoProxy);
    }
    if (proxy.type() != QNetworkProxy::NoProxy) {
        proxy.setHostName(host);
        proxy.setPort(quint16(port));
        proxy.setUser(user);
        proxy.setPassword(password);
    }
    QNetworkProxy::setApplicationProxy(proxy);
}

void NetJob::setDefaults(int timeoutMs, int maxRetries) {
    s_defaultTimeout = timeoutMs > 0 ? timeoutMs : 20000;
    s_defaultRetries = maxRetries >= 0 ? maxRetries : 2;
}

QNetworkAccessManager* NetJob::accessManager() {
    static QNetworkAccessManager nam;
    return &nam;
}

// --------------------------------------------------- NetworkStatusMonitor ---
NetworkStatusMonitor& NetworkStatusMonitor::instance() {
    static NetworkStatusMonitor monitor;
    return monitor;
}

void NetworkStatusMonitor::startMonitoring(int intervalSeconds) {
    auto* timer = new QTimer(this);
    timer->setInterval(intervalSeconds * 1000);
    connect(timer, &QTimer::timeout, this, &NetworkStatusMonitor::probe);
    probe();
    timer->start();
}

void NetworkStatusMonitor::setHardOffline(bool offline) {
    m_hardOffline = offline;
    if (offline && m_online) {
        m_online = false;
        Q_EMIT onlineStateChanged(false);
    } else if (!offline && !m_online && m_consecutiveFailures == 0) {
        m_online = true;
        Q_EMIT onlineStateChanged(true);
    }
}

void NetworkStatusMonitor::probe() {
    if (m_hardOffline) return;
    auto* nam = NetJob::accessManager();
    QNetworkRequest req(QUrl(QStringLiteral("https://piston-meta.mojang.com/mc/game/")
                             "version_manifest_v2.json"));
    req.setTransferTimeout(8000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    auto* reply = nam->head(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const bool ok = reply->error() == QNetworkReply::NoError;
        reply->deleteLater();
        if (NetJob::isForcedOffline()) return;
        if (ok) {
            m_consecutiveFailures = 0;
            if (!m_online) {
                m_online = true;
                Q_EMIT onlineStateChanged(true);
            }
        } else {
            ++m_consecutiveFailures;
            if (m_consecutiveFailures >= 2 && m_online) {
                m_online = false;
                Q_EMIT onlineStateChanged(false);
            }
        }
    });
}

}  // namespace OpenBlock::Net
