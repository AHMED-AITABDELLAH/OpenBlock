// modplatform/ModrinthAPI.h — Modrinth API v2 client: search, project info,
// versions, version-by-hash update checks, dependency resolution, downloads.
#pragma once

#include "../core/Task.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace OpenBlock::ModPlatform {

struct ModrinthSearchResult {
    QString projectId;      // "AABBCCDD" id
    QString slug;
    QString title;
    QString description;
    QStringList categories;
    QString loader;         // project loader (from facets at search time)
    int downloads = 0;
    QString iconUrl;
    QString dateModified;
};

struct ModrinthFile {
    QString url;
    QString fileName;
    QString sha1;
    qint64 sizeBytes = 0;
    bool primary = false;
};

struct ModrinthVersion {
    QString versionId;
    QString versionNumber;
    QString projectId;
    QString versionType;    // release/beta/alpha
    QString gameVersion;    // first compatible MC version
    QStringList gameVersions;
    QStringList loaders;
    QList<ModrinthFile> files;
    // Dependencies: projectId + required versionId (empty = latest).
    struct Dep {
        QString projectId;
        QString versionId;
        bool required = true;
    };
    QList<Dep> dependencies;
};

class ModrinthAPI {
   public:
    static QString base() { return QStringLiteral("https://api.modrinth.com/v2"); }

    /// Blocking JSON GET through the NetJob cache (offline → stale cache).
    static QByteArray get(const QString& path, QString* error = nullptr);

    /// Search projects. `facets` maps category names, e.g.
    /// [["categories:fabric"],["versions:1.20.4"],["project_type:mod"]].
    static QList<ModrinthSearchResult> search(const QString& query,
                                              const QStringList& facets,
                                              int limit = 20, QString* error = nullptr);

    /// Versions of a project, newest first.
    static QList<ModrinthVersion> projectVersions(const QString& projectIdOrSlug,
                                                  const QString& loader = {},
                                                  const QString& gameVersion = {},
                                                  QString* error = nullptr);

    /// Version by file hash (sha1) — used for update checks of installed jars.
    static ModrinthVersion versionBySha1(const QString& sha1, QString* error = nullptr);

    /// Latest version matching loader+gameVersion (empty list → invalid).
    static ModrinthVersion latestVersion(const QString& projectIdOrSlug,
                                         const QString& loader,
                                         const QString& gameVersion,
                                         QString* error = nullptr);

    /// Resolve a version + its required dependencies recursively (dedup by id).
    static QList<ModrinthVersion> resolveDependencies(const ModrinthVersion& root,
                                                      const QString& loader,
                                                      const QString& gameVersion,
                                                      QString* error = nullptr);

    /// Parse helpers (public for tests).
    static ModrinthVersion parseVersion(const QJsonObject& obj);
    static ModrinthSearchResult parseSearch(const QJsonObject& obj);
};

}  // namespace OpenBlock::ModPlatform
