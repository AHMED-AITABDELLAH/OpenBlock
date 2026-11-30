// minecraft/Assets.cpp
#include "Assets.h"

#include "../core/FileSystem.h"

#include <QFile>
#include "../core/Json.h"

#include <QJsonArray>
#include <QJsonObject>

namespace OpenBlock::Minecraft {

AssetIndex AssetIndex::parse(const QByteArray& json, QString* error) {
    AssetIndex idx;
    const QJsonObject root = Json::parseObject(json, error);
    if (root.isEmpty()) return idx;
    idx.id = Json::getString(root, "id");
    idx.virtualAssets = Json::getBool(root, "virtual");
    idx.mapToResources = Json::getBool(root, "map_to_resources");
    const QJsonObject objects = Json::getObject(root, "objects");
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        AssetObject obj;
        obj.hash = Json::getString(o, "hash");
        obj.size = Json::getInt64(o, "size");
        if (obj.hash.isEmpty()) continue;  // defensive
        idx.objects.insert(it.key(), obj);
    }
    return idx;
}

QString AssetIndex::objectPath(const QString& objectsDir, const QString& hash) {
    const QString prefix = hash.left(2);
    return objectsDir + u'/' + prefix + u'/' + hash;
}

QString AssetIndex::objectUrl(const QString& hash) {
    return QStringLiteral("https://resources.download.minecraft.net/%1/%2").arg(hash.left(2), hash);
}

int AssetIndex::buildVirtualLayout(const AssetIndex& index, const QString& objectsDir,
                                   const QString& virtualDir, QString* error) {
    int mapped = 0;
    for (auto it = index.objects.begin(); it != index.objects.end(); ++it) {
        const QString stored = objectPath(objectsDir, it.value().hash);
        if (!FS::isFile(stored)) continue;
        const QString target = virtualDir + u'/' + it.key();
        if (!FS::ensureFilePathExists(target, error)) return mapped;
        // Hardlink when possible (same volume), else copy.
        QFile storedFile(stored);
        if (storedFile.exists(target) || QFile::exists(target)) {
            // Already mapped; verify size and refresh if stale.
            if (QFile(target).size() == QFile(stored).size()) {
                ++mapped;
                continue;
            }
            QFile::remove(target);
        }
        if (QFile::link(stored, target) || QFile::copy(stored, target)) {
            ++mapped;
        } else if (error) {
            *error = QStringLiteral("Cannot map %1").arg(it.key());
            return mapped;
        }
    }
    return mapped;
}

QList<QString> AssetIndex::missingObjects(const QString& objectsDir) const {
    QList<QString> missing;
    for (auto it = objects.begin(); it != objects.end(); ++it) {
        const QString stored = objectPath(objectsDir, it.value().hash);
        if (!FS::isFile(stored)) {
            missing << it.value().hash;
            continue;
        }
        if (QFile(stored).size() != it.value().size) missing << it.value().hash;
    }
    missing.removeAll({});
    missing.removeDuplicates();
    return missing;
}

}  // namespace OpenBlock::Minecraft
