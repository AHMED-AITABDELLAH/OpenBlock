// core/UpdateChecker.cpp
#include "UpdateChecker.h"

#include "AppConfig.h"

#include "Json.h"
#include "net/Net.h"

#include <QEventLoop>
#include <QList>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>

namespace OpenBlock {

QString UpdateChecker::configuredRepo() {
    return QString::fromUtf8(OPENBLOCK_UPDATES_REPO);
}

int UpdateChecker::compareVersions(const QString& a, const QString& b) {
    // Normalise by stripping trailing zero segments: 1.0 == 1.0.0.
    const auto norm = [](const QVersionNumber& v) {
        QList<int> parts = v.segments();
        while (parts.size() > 1 && parts.last() == 0) parts.removeLast();
        return QVersionNumber(parts);
    };
    const QVersionNumber va = norm(QVersionNumber::fromString(a));
    const QVersionNumber vb = norm(QVersionNumber::fromString(b));
    if (va < vb) return -1;
    if (va > vb) return 1;
    return 0;
}

bool UpdateChecker::check(const QString& currentVersion, QString* latestTagOut,
                          QString* releaseUrlOut, QString* errorOut) {
    const QString repo = configuredRepo();
    if (repo.isEmpty() || repo.startsWith(QStringLiteral("example"))) {
        if (errorOut) *errorOut = QStringLiteral("Update check not configured");
        return false;
    }
    Net::RequestSpec spec;
    spec.url = QUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(repo));
    spec.cacheMode = Net::CacheMode::NoCache;
    spec.maxRetries = 0;
    spec.timeoutMs = 15000;
    spec.headers.insert(QStringLiteral("Accept"), QStringLiteral("application/vnd.github+json"));
    Net::NetRequest req(spec);
    QEventLoop loop;
    QObject::connect(&req, &Task::finished, [&](bool) { loop.quit(); });
    QTimer::singleShot(20000, &loop, &QEventLoop::quit);
    req.start();
    loop.exec();
    if (!req.succeeded()) {
        if (errorOut) *errorOut = req.failReason();
        return false;
    }
    const QJsonObject obj = Json::parseObject(req.data(), errorOut);
    const QString tag = Json::getString(obj, "tag_name");
    const QString url = Json::getString(obj, "html_url");
    if (tag.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("No tag in release metadata");
        return false;
    }
    const QString tagClean = tag.startsWith(u'v') ? tag.mid(1) : tag;
    if (compareVersions(currentVersion, tagClean) < 0) {
        if (latestTagOut) *latestTagOut = tag;
        if (releaseUrlOut) *releaseUrlOut = url;
        return true;  // newer release available
    }
    return false;  // up to date
}

}  // namespace OpenBlock
