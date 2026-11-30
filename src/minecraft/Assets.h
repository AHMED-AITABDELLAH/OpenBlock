// minecraft/Assets.h — Mojang asset index: hashed object store + virtual/legacy mapping.
#pragma once

#include "../minecraft/VersionFile.h"

#include <QMap>
#include <QString>

namespace OpenBlock::Minecraft {

struct AssetObject {
    QString hash;   // sha1
    qint64 size = 0;
};

/// Parsed asset index JSON.
class AssetIndex {
   public:
    QMap<QString, AssetObject> objects;  // name (e.g. "minecraft/sounds/...") -> object
    bool virtualAssets = false;          // index.virtual
    bool mapToResources = false;         // index.map_to_resources (1.6-ish)
    QString id;

    /// Defensive parse.
    static AssetIndex parse(const QByteArray& json, QString* error = nullptr);

    /// Object store path for a hash: <assetsObjectsDir>/<hash[0:2]>/<hash>.
    static QString objectPath(const QString& objectsDir, const QString& hash);

    /// Download URL for an object hash (Mojang resources endpoint).
    static QString objectUrl(const QString& hash);

    /// Build the virtual/legacy mapped layout under `virtualDir` by hardlinking (or
    /// copying) stored objects to their original names. Returns number of entries mapped.
    static int buildVirtualLayout(const AssetIndex& index, const QString& objectsDir,
                                  const QString& virtualDir, QString* error = nullptr);

    /// Missing objects (present in index, absent/corrupt in store) — used by repair.
    QList<QString> missingObjects(const QString& objectsDir) const;
};

}  // namespace OpenBlock::Minecraft
