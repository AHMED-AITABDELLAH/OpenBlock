// minecraft/GameDownloader.cpp
#include "GameDownloader.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Paths.h"
#include "../net/Net.h"

#include <QDir>

namespace OpenBlock::Minecraft {

namespace {
bool fileOk(const QString& path, const QString& sha1, qint64 size) {
    if (!FS::isFile(path)) return false;
    if (size > 0 && QFile(path).size() != size) return false;
    if (!sha1.isEmpty() && !FS::verifyHash(path, sha1)) return false;
    return true;
}
}  // namespace

QList<GameDownloader::MissingFile> GameDownloader::missingFiles(const ResolvedProfile& profile,
                                                                const DownloadContext& ctx) {
    QList<MissingFile> out;
    // Client jar.
    if (profile.clientDownload.valid() &&
        !fileOk(ctx.clientJarPath, profile.clientDownload.sha1, profile.clientDownload.size)) {
        out.push_back({profile.clientDownload.url, ctx.clientJarPath, profile.clientDownload.sha1,
                       profile.clientDownload.size});
    }
    // Libraries (applicable only).
    for (const Library& lib : profile.applicableLibraries(ctx.rules)) {
        const DownloadInfo d = lib.downloadFor(ctx.rules.os);
        if (!d.valid()) continue;
        const QString dest = ctx.librariesDir + u'/' + lib.storagePath();
        if (!fileOk(dest, d.sha1, d.size)) {
            out.push_back({d.url, dest, d.sha1, d.size});
        }
        // Legacy natives classifier jars are downloaded too (extracted at launch).
        const QString classifier = lib.nativesClassifier(ctx.rules.os);
        if (!classifier.isEmpty() && lib.classifiers.contains(classifier)) {
            const DownloadInfo nd = lib.classifiers.value(classifier);
            // classifier path: <artifact>-<version>-<classifier>.jar
            QString rel = lib.coords.path();
            rel.replace(QStringLiteral(".jar"),
                        QStringLiteral("-%1.jar").arg(classifier));
            const QString cdest = ctx.librariesDir + u'/' + rel;
            if (!fileOk(cdest, nd.sha1, nd.size)) {
                out.push_back({nd.url, cdest, nd.sha1, nd.size});
            }
        }
    }
    // Asset index.
    if (profile.assetIndex.valid()) {
        const QString indexDest = ctx.indexesDir + u'/' + profile.assetIndex.id + QStringLiteral(".json");
        if (!fileOk(indexDest, profile.assetIndex.sha1, profile.assetIndex.size)) {
            out.push_back({profile.assetIndex.url, indexDest, profile.assetIndex.sha1,
                           profile.assetIndex.size});
        }
    }
    // Logging config.
    if (profile.loggingFile.valid()) {
        const QString logDest =
            ctx.metaCacheDir + QStringLiteral("/log-configs/") + profile.loggingFileId;
        if (!fileOk(logDest, profile.loggingFile.sha1, profile.loggingFile.size)) {
            out.push_back({profile.loggingFile.url, logDest, profile.loggingFile.sha1,
                           profile.loggingFile.size});
        }
    }
    return out;
}

TaskPtr GameDownloader::task(const ResolvedProfile& profile, const DownloadContext& ctx,
                             DownloadSummary* summary, int maxConcurrent) {
    auto* job = new Net::NetJob(QStringLiteral("Download game files"), maxConcurrent);

    // 1) Client jar
    if (profile.clientDownload.valid()) {
        Net::RequestSpec spec;
        spec.url = QUrl(profile.clientDownload.url);
        spec.destPath = ctx.clientJarPath;
        spec.hashMode = Net::HashMode::Sha1;
        spec.expectedHash = profile.clientDownload.sha1;
        spec.expectedSize = profile.clientDownload.size;
        spec.cacheMode = Net::CacheMode::NoCache;
        job->addRequest(spec);
    }

    // 2) Libraries + natives classifier jars
    const QList<MissingFile> missing = missingFiles(profile, ctx);
    for (const MissingFile& f : missing) {
        if (f.url == profile.clientDownload.url) continue;  // already queued
        Net::RequestSpec spec;
        spec.url = QUrl(f.url);
        spec.destPath = f.destPath;
        if (!f.sha1.isEmpty()) {
            spec.hashMode = Net::HashMode::Sha1;
            spec.expectedHash = f.sha1;
        }
        spec.expectedSize = f.size;
        spec.cacheMode = Net::CacheMode::NoCache;
        job->addRequest(spec);
    }

    // 3) Asset index + objects (queued via a JSON step so objects can be enumerated
    //    after the index is fetched; NetJob supports callbacks that append more work
    //    only before start, so we fetch the index first in a nested job if needed).
    //    Simplification: read the (possibly just-downloaded) index from disk at task
    //    build time when present; otherwise schedule the index first and enumerate
    //    objects in its callback by appending a second-stage NetJob started from it.
    const QString indexDest =
        ctx.indexesDir + u'/' + profile.assetIndex.id + QStringLiteral(".json");
    QByteArray indexBytes;
    const bool indexOnDisk = fileOk(indexDest, profile.assetIndex.sha1, profile.assetIndex.size);
    if (indexOnDisk) {
        indexBytes = FS::readBinaryFile(indexDest);
    }

    QList<QPair<QString, AssetObject>> objects;
    AssetIndex index;
    if (!indexBytes.isEmpty()) {
        index = AssetIndex::parse(indexBytes);
        objects = QList<QPair<QString, AssetObject>>();
        for (auto it = index.objects.begin(); it != index.objects.end(); ++it) {
            const QString dest = AssetIndex::objectPath(ctx.objectsDir, it.value().hash);
            if (!fileOk(dest, it.value().hash, it.value().size)) {
                objects.append({it.key(), it.value()});
            }
        }
        if (summary) summary->assetsUpToDate = index.objects.size() - objects.size();
    }

    if (!profile.assetIndex.valid()) {
        // nothing else to do
    } else if (!indexOnDisk) {
        // Two-stage: stage A downloads index + libs; stage B downloads objects
        // (filled by stage A's addJson callback; SequentialTask chains them).
        auto* stageB = new Net::NetJob(QStringLiteral("Download assets"), maxConcurrent);
        // Stage A's index callback:
        Net::RequestSpec indexSpec;
        indexSpec.url = QUrl(profile.assetIndex.url);
        indexSpec.destPath = indexDest;
        indexSpec.hashMode = Net::HashMode::Sha1;
        indexSpec.expectedHash = profile.assetIndex.sha1;
        indexSpec.expectedSize = profile.assetIndex.size;
        indexSpec.cacheMode = Net::CacheMode::Default;
        job->addJson(indexSpec, [stageB, ctx, summary](const QByteArray& bytes) {
            const AssetIndex idx = AssetIndex::parse(bytes);
            int upToDate = 0;
            QList<QPair<QString, AssetObject>> objs;
            for (auto it = idx.objects.begin(); it != idx.objects.end(); ++it) {
                const QString dest = AssetIndex::objectPath(ctx.objectsDir, it.value().hash);
                if (FS::isFile(dest) && QFile(dest).size() == it.value().size) {
                    ++upToDate;
                    continue;
                }
                objs.append({it.key(), it.value()});
            }
            if (summary) summary->assetsUpToDate = upToDate;
            for (const auto& pair : objs) {
                Net::RequestSpec s;
                s.url = QUrl(AssetIndex::objectUrl(pair.second.hash));
                s.destPath = AssetIndex::objectPath(ctx.objectsDir, pair.second.hash);
                s.hashMode = Net::HashMode::Sha1;
                s.expectedHash = pair.second.hash;
                s.expectedSize = pair.second.size;
                s.cacheMode = Net::CacheMode::NoCache;
                stageB->addRequest(s);
            }
            if (summary) summary->assetsDownloaded = objs.size();
        });
        // SequentialTask chains: stage A (libs+index), then stage B (objects).
        auto* wrapper = new SequentialTask(QStringLiteral("Download game"));
        wrapper->addTask(TaskPtr(job));
        wrapper->addTask(TaskPtr(stageB));
        return TaskPtr(wrapper);
    } else {
        // Index already present: queue objects directly.
        if (summary) summary->assetsDownloaded = int(objects.size());
        for (const auto& pair : objects) {
            Net::RequestSpec s;
            s.url = QUrl(AssetIndex::objectUrl(pair.second.hash));
            s.destPath = AssetIndex::objectPath(ctx.objectsDir, pair.second.hash);
            s.hashMode = Net::HashMode::Sha1;
            s.expectedHash = pair.second.hash;
            s.expectedSize = pair.second.size;
            s.cacheMode = Net::CacheMode::NoCache;
            job->addRequest(s);
        }
    }

    if (summary) {
        summary->filesDownloaded = job->requestCount();
        summary->clientJarDownloaded = profile.clientDownload.valid();
        summary->assetIndexDownloaded = !indexOnDisk && profile.assetIndex.valid();
    }
    return TaskPtr(job);
}

bool GameDownloader::finalizeAssets(const ResolvedProfile& profile, const DownloadContext& ctx,
                                    QString* error) {
    if (!profile.assetIndex.valid()) return true;
    const QString indexDest =
        ctx.indexesDir + u'/' + profile.assetIndex.id + QStringLiteral(".json");
    const QByteArray bytes = FS::readBinaryFile(indexDest);
    if (bytes.isEmpty()) {
        if (error) *error = QStringLiteral("Asset index %1 not found").arg(profile.assetIndex.id);
        return false;
    }
    const AssetIndex index = AssetIndex::parse(bytes);
    if (index.virtualAssets || index.mapToResources) {
        const QString virtualDir =
            Paths::assetVirtualDir() + u'/' + (profile.assetsId.isEmpty() ? profile.assetIndex.id
                                                                          : profile.assetsId);
        const int mapped =
            AssetIndex::buildVirtualLayout(index, ctx.objectsDir, virtualDir, error);
        if (mapped < 0) return false;
    }
    return true;
}

bool GameDownloader::checkDiskSpace(const QString& targetPath, qint64 requiredBytes,
                                    QString* message) {
    const qint64 avail = FS::freeDiskSpace(targetPath);
    if (avail >= requiredBytes) return true;
    if (message) {
        *message = QStringLiteral("Not enough disk space at %1: need %2 MB, have %3 MB")
                       .arg(targetPath)
                       .arg(requiredBytes / (1024 * 1024))
                       .arg(avail / (1024 * 1024));
    }
    return false;
}

}  // namespace OpenBlock::Minecraft
