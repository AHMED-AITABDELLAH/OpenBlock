// minecraft/Manifest.cpp
#include "Manifest.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../net/Net.h"
#include "../core/Paths.h"

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonObject>
#include <QTimer>

namespace OpenBlock::Minecraft {

namespace {
QString cachePath() { return Paths::metaCacheDir() + QStringLiteral("/version_manifest_v2.json"); }

struct ManifestState {
    QList<ManifestVersion> versions;
    QString latestRelease;
    QString latestSnapshot;
    bool loaded = false;
};

ManifestState& state() {
    static ManifestState s;
    return s;
}

void ensureLoaded() {
    auto& s = state();
    if (s.loaded) return;
    // Try stale cache synchronously; network refresh happens via fetchTask()/load().
    const QByteArray raw = FS::readBinaryFile(cachePath());
    if (!raw.isEmpty()) {
        QString err, rel, snap;
        s.versions = MojangManifest::parse(raw, &err, &rel, &snap);
        s.latestRelease = rel;
        s.latestSnapshot = snap;
    }
    s.loaded = true;
}
}  // namespace

QList<ManifestVersion> MojangManifest::parse(const QByteArray& json, QString* error,
                                             QString* latestReleaseOut,
                                             QString* latestSnapshotOut) {
    QList<ManifestVersion> out;
    const QJsonObject root = Json::parseObject(json, error);
    if (root.isEmpty()) {
        if (error && error->isEmpty()) *error = QStringLiteral("Manifest JSON is empty");
        return out;
    }
    if (latestReleaseOut) *latestReleaseOut = Json::getString(root, "latest");
    const QJsonObject latest = Json::getObject(root, "latest");
    if (latestReleaseOut) *latestReleaseOut = Json::getString(latest, "release");
    if (latestSnapshotOut) *latestSnapshotOut = Json::getString(latest, "snapshot");
    const QJsonArray arr = Json::getArray(root, "versions");
    for (const QJsonValue& v : arr) {
        if (!v.isObject()) continue;
        const QJsonObject o = v.toObject();
        ManifestVersion mv;
        mv.id = Json::getString(o, "id");
        mv.type = Json::getString(o, "type");
        mv.url = Json::getString(o, "url");
        mv.time = Json::getString(o, "time");
        mv.releaseTime = Json::getString(o, "releaseTime");
        mv.sha1 = Json::getString(o, "sha1");
        mv.complianceLevel = Json::getInt(o, "complianceLevel");
        if (mv.id.isEmpty() || mv.url.isEmpty()) continue;  // defensive
        out.push_back(mv);
    }
    return out;
}

QList<ManifestVersion> MojangManifest::load(bool allowNetwork, bool* fromCache, QString* error) {
    auto& s = state();
    if (fromCache) *fromCache = false;
    if (allowNetwork && !Net::NetJob::isForcedOffline()) {
        Net::RequestSpec spec;
        spec.url = QUrl(manifestUrl());
        spec.cacheMode = Net::CacheMode::Default;  // ETag-aware
        spec.timeoutMs = 10000;
        spec.maxRetries = 1;
        Net::NetRequest req(spec);
        QEventLoop loop;
        QObject::connect(&req, &Task::finished, [&](bool) { loop.quit(); });
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        req.start();
        loop.exec();
        if (req.succeeded()) {
            QString rel, snap, err;
            s.versions = parse(req.data(), &err, &rel, &snap);
            s.latestRelease = rel;
            s.latestSnapshot = snap;
            s.loaded = true;
            if (error) error->clear();
            return s.versions;
        }
        if (error) *error = QStringLiteral("Network fetch failed: %1").arg(req.failReason());
    }
    // Stale cache fallback.
    ensureLoaded();
    if (fromCache) *fromCache = true;
    return s.versions;
}

QString MojangManifest::latestRelease() {
    ensureLoaded();
    return state().latestRelease;
}

QString MojangManifest::latestSnapshot() {
    ensureLoaded();
    return state().latestSnapshot;
}

QString MojangManifest::versionUrl(const QString& id) {
    ensureLoaded();
    for (const ManifestVersion& v : state().versions) {
        if (v.id == id) return v.url;
    }
    return {};
}

QList<ManifestVersion> MojangManifest::versionsOfType(const QString& type) {
    ensureLoaded();
    QList<ManifestVersion> out;
    for (const ManifestVersion& v : state().versions) {
        if (v.type == type) out.push_back(v);
    }
    return out;
}

TaskPtr MojangManifest::fetchTask() {
    auto* job = new Net::NetJob(QStringLiteral("Refresh version manifest"), 1);
    Net::RequestSpec spec;
    spec.url = QUrl(manifestUrl());
    spec.cacheMode = Net::CacheMode::Default;
    job->addJson(spec, [](const QByteArray& data) {
        auto& s = state();
        QString rel, snap, err;
        s.versions = parse(data, &err, &rel, &snap);
        s.latestRelease = rel;
        s.latestSnapshot = snap;
        s.loaded = true;
    });
    return TaskPtr(job);
}

}  // namespace OpenBlock::Minecraft
