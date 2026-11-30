// net/Net.h — NetJob/NetRequest layer: conditional GET caching, hash validation,
// retry with exponential backoff, mirror fallback, graceful offline degradation.
#pragma once

#include "../core/Task.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace OpenBlock::Net {

enum class HashMode { None, Sha1, Sha256, Md5 };
enum class CacheMode {
    Default,     // conditional GET; serve stale copy when the network fails
    NoCache,     // bypass disk cache entirely
    ForceCache   // don't hit network at all unless no cached copy exists
};

struct RequestSpec {
    QUrl url;
    QStringList mirrors;                       // tried in order after `url` fails
    QString destPath;                          // final file target (empty = bytes only)
    HashMode hashMode = HashMode::None;
    QString expectedHash;                      // lowercase hex
    qint64 expectedSize = 0;                   // 0 = don't check
    CacheMode cacheMode = CacheMode::Default;
    bool useEtag = true;                       // If-None-Match / If-Modified-Since
    int maxRetries = 2;                        // retries per URL (exponential backoff)
    int timeoutMs = 20000;
    QMap<QString, QString> headers;
    QString userAgentOverride;                 // empty = global default
};

/// One HTTP download/request. Event-loop driven (never blocks a thread).
class NetRequest : public Task {
    Q_OBJECT
   public:
    explicit NetRequest(RequestSpec spec, QObject* parent = nullptr);
    void start() override;
    void abort() override;

    /// Resulting bytes (for byte sinks). Valid after success.
    const QByteArray& data() const { return m_data; }
    /// True if served from the local cache (stale or fresh) rather than the network.
    bool servedFromCache() const { return m_fromCache; }
    const RequestSpec& spec() const { return m_spec; }

   protected:
    void execute() override {}  // event-loop only
    bool useThreadPool() const override { return false; }

   private:
    enum class Phase { Idle, Downloading, Backoff, Done };
    void tryNextUrl();
    void beginAttempt(const QUrl& url, bool conditional);
    void onReplyFinished();
    void validateAndFinish(const QString& etag);
    void validateAndFinish();
    bool checkCacheForStaleFallback();
    void scheduleRetry();

    RequestSpec m_spec;
    QByteArray m_data;
    bool m_fromCache = false;
    int m_urlIndex = 0;
    int m_retryCount = 0;
    int m_attemptInUrl = 0;
    bool m_aborting = false;
    QNetworkReply* m_reply = nullptr;
    QTimer* m_backoffTimer = nullptr;
    qint64 m_received = 0;
    qint64 m_contentLength = -1;
    QElapsedTimer m_speedTimer;
    quint64 m_bytesThisSecond = 0;
};

/// JSON convenience request: GET and hand parsed bytes to a callback.
/// The callback runs on the caller (event-loop) thread after success.
class JsonRequest : public NetRequest {
    Q_OBJECT
   public:
    JsonRequest(RequestSpec spec, std::function<void(const QByteArray&)> onSuccess,
                QObject* parent = nullptr)
        : NetRequest(std::move(spec), parent), m_onSuccess(std::move(onSuccess)) {}

   private:
    std::function<void(const QByteArray&)> m_onSuccess;
};

/// A group of NetRequests executed with bounded parallelism (a Task — composable).
class NetJob : public Task {
    Q_OBJECT
   public:
    explicit NetJob(const QString& jobName, int maxConcurrent = -1, QObject* parent = nullptr);

    void addRequest(const RequestSpec& spec);
    void addJson(const RequestSpec& spec, std::function<void(const QByteArray&)> onSuccess);
    void start() override;
    void abort() override;

    /// Number of sub-requests.
    int requestCount() const { return int(m_specs.size()); }

    /// Result bytes of the i-th (byte) request, in add order.
    const QByteArray& resultAt(int i) const { return m_results[i]; }
    bool requestFromCacheAt(int i) const { return m_fromCache[i]; }

    /// Default user agent used for all requests (configurable via Settings).
    static QString globalUserAgent();
    static void setGlobalUserAgent(const QString& ua);

    /// Forced offline mode: every request fails fast (never touches the network).
    static void setForcedOffline(bool offline);
    static bool isForcedOffline();

    /// Configure proxy (settings plumbing); pass invalid QNetworkProxy to reset.
    static void configureProxy(const QString& type, const QString& host, int port,
                               const QString& user, const QString& password);
    /// Configure request timeout / retries defaults from settings.
    static void setDefaults(int timeoutMs, int maxRetries);

    static QNetworkAccessManager* accessManager();

   protected:
    bool useThreadPool() const override { return false; }

   private:
    void onSubFinished();
    void scheduleFirst();

    struct Entry {
        RequestSpec spec;
        std::function<void(const QByteArray&)> onSuccess;
    };
    QList<Entry> m_specs;
    QList<QByteArray> m_results;
    QList<bool> m_fromCache;
    QList<QPointer<NetRequest>> m_active;
    int m_maxConcurrent;
    int m_doneCount = 0;
    QString m_firstError;
    static QString s_userAgent;
    static bool s_forcedOffline;
    static int s_defaultTimeout;
    static int s_defaultRetries;
    friend class NetRequest;  // shares forced-offline / default timeout state
};

/// Simple network-reachability heuristic for the UI indicator:
/// pings a configured endpoint with a short timeout, cached result.
class NetworkStatusMonitor : public QObject {
    Q_OBJECT
   public:
    static NetworkStatusMonitor& instance();
    void startMonitoring(int intervalSeconds = 30);
    /// Last known state (true = assumed online).
    bool online() const { return m_online; }
    /// Force the indicator offline (used by Force offline mode setting).
    void setHardOffline(bool offline);

   Q_SIGNALS:
    void onlineStateChanged(bool online);

   private:
    NetworkStatusMonitor() = default;
    void probe();
    bool m_online = true;
    bool m_hardOffline = false;
    int m_consecutiveFailures = 0;
};

/// Read a URL from the meta cache if present (returns bytes, ok=false on miss).
bool metaCacheLookup(const QUrl& url, QByteArray* outBytes, QString* outEtag);
/// Store bytes in the meta cache.
void metaCacheStore(const QUrl& url, const QByteArray& bytes, const QString& etag);

}  // namespace OpenBlock::Net
