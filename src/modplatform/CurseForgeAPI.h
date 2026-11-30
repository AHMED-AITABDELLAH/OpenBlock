// modplatform/CurseForgeAPI.h — CurseForge API client (user-supplied key).
#pragma once

#include <QList>
#include <QString>

namespace OpenBlock::ModPlatform {

struct CurseForgeSearchResult {
    int projectId = 0;
    QString name;
    QString slug;
    QString summary;
    int downloads = 0;
    QString dateModified;
};

struct CurseForgeFile {
    int fileId = 0;
    QString fileName;
    QString downloadUrl;
    QString sha1;
    qint64 sizeBytes = 0;
    QString releaseType;  // release/beta/alpha
};

class CurseForgeAPI {
   public:
    static QString base() { return QStringLiteral("https://api.curseforge.com/v1"); }

    /// API key management (stored via the Keychain, key name "cf-api-key").
    static bool setApiKey(const QString& key);
    static QString apiKey();
    static bool hasApiKey() { return !apiKey().isEmpty(); }

    /// Blocking GET with the key; empty + error when unconfigured.
    static QByteArray get(const QString& path, QString* error = nullptr);

    static QList<CurseForgeSearchResult> search(const QString& query, int classId,
                                                const QString& gameVersion,
                                                QString* error = nullptr);
    static QList<CurseForgeFile> projectFiles(int projectId, const QString& gameVersion,
                                              QString* error = nullptr);
    /// Resolve modpack files: projectID/fileID pairs → download info.
    static CurseForgeFile fileInfo(int projectId, int fileId, QString* error = nullptr);
};

}  // namespace OpenBlock::ModPlatform
