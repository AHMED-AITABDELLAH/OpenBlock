// minecraft/Manifest.h — Mojang version manifest (fetch + cache + offline stale).
#pragma once

#include "../core/Task.h"

#include <QList>
#include <QString>

class QJsonObject;

namespace OpenBlock::Minecraft {

struct ManifestVersion {
    QString id;
    QString type;         // release | snapshot | old_beta | old_alpha | experimental
    QString url;          // version JSON url
    QString time;
    QString releaseTime;
    QString sha1;         // manifest v2 checksum of the version JSON
    int complianceLevel = 0;
};

/// Version manifest access with disk cache; degrades to stale cache when offline.
class MojangManifest {
   public:
    static QString manifestUrl() {
        return QStringLiteral("https://piston-meta.mojang.com/mc/game/version_manifest_v2.json");
    }

    /// Load manifest. When `allowNetwork` is false or the network fails, the stale
    /// cache is used; `fromCache` reports which happened. Blocking convenience for
    /// tests/tools — the UI uses fetchTask().
    static QList<ManifestVersion> load(bool allowNetwork, bool* fromCache = nullptr,
                                       QString* error = nullptr);

    /// Latest release / snapshot ids (from the most recent load).
    static QString latestRelease();
    static QString latestSnapshot();

    /// URL of a specific version's JSON (empty if unknown).
    static QString versionUrl(const QString& id);

    /// List versions of a given type, newest first.
    static QList<ManifestVersion> versionsOfType(const QString& type);

    /// Parse the manifest JSON into entries (used by fetch task and tests).
    static QList<ManifestVersion> parse(const QByteArray& json, QString* error = nullptr,
                                        QString* latestReleaseOut = nullptr,
                                        QString* latestSnapshotOut = nullptr);

    /// Fetch task: refreshes the cache via NetJob (cancellable, offline-safe).
    static TaskPtr fetchTask();
};

}  // namespace OpenBlock::Minecraft
