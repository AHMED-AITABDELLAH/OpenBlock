// minecraft/GameDownloader.h — orchestrates downloading everything a resolved
// profile needs: client jar, libraries (+natives classifier jars), asset index and
// objects, and the log4j logging config. All work happens in a cancellable NetJob.
#pragma once

#include "../core/Task.h"
#include "../minecraft/Assets.h"
#include "../minecraft/Profile.h"
#include "../minecraft/VersionFile.h"

#include <QString>
#include <functional>

namespace OpenBlock::Minecraft {

struct DownloadContext {
    QString librariesDir;    // shared library store
    QString objectsDir;      // hashed asset object store
    QString indexesDir;      // asset index JSONs
    QString clientJarPath;   // destination for the client jar
    QString metaCacheDir;    // version/manifest metadata cache
    RuleContext rules;
};

/// Result summary after a download run.
struct DownloadSummary {
    int filesDownloaded = 0;
    int filesUpToDate = 0;
    qint64 bytesDownloaded = 0;
    int assetsDownloaded = 0;
    int assetsUpToDate = 0;
    bool clientJarDownloaded = false;
    bool assetIndexDownloaded = false;
};

class GameDownloader {
   public:
    /// Enumerate missing/corrupt files for a resolved profile (offline check).
    struct MissingFile {
        QString url;
        QString destPath;
        QString sha1;
        qint64 size = 0;
    };
    static QList<MissingFile> missingFiles(const ResolvedProfile& profile,
                                           const DownloadContext& ctx);

    /// Build the full download task (cancellable NetJob). Downloads only what is
    /// missing or hash-corrupt; verifies SHA-1 of every artifact.
    static TaskPtr task(const ResolvedProfile& profile, const DownloadContext& ctx,
                        DownloadSummary* summary = nullptr, int maxConcurrent = 10);

    /// After assets are downloaded: build virtual/legacy layout when the index wants it.
    static bool finalizeAssets(const ResolvedProfile& profile, const DownloadContext& ctx,
                               QString* error = nullptr);

    /// Disk-space preflight: returns false + human message when below threshold.
    static bool checkDiskSpace(const QString& targetPath, qint64 requiredBytes,
                               QString* message = nullptr);
};

}  // namespace OpenBlock::Minecraft
