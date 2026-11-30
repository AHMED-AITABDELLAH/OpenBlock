// minecraft/VersionFile.h — full parse of Mojang version JSONs (all eras) + patches.
#pragma once

#include "../minecraft/Maven.h"
#include "../minecraft/Rule.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <optional>

namespace OpenBlock::Minecraft {

struct DownloadInfo {
    QString url;
    QString sha1;
    qint64 size = 0;
    bool valid() const { return !url.isEmpty(); }
};

/// One library entry of a version JSON.
struct Library {
    MavenKoordinate coords;             // parsed from "name"
    QString name;                       // raw serialized name
    QJsonArray rules;                   // raw rule array (evaluated lazily)
    QMap<QString, QString> natives;     // os -> classifier (pre-1.19 style)
    DownloadInfo artifact;              // downloads.artifact
    QMap<QString, DownloadInfo> classifiers;  // downloads.classifiers
    QString legacyUrlBase;              // old-style "url" base (joined with maven path)
    bool extractExcludeMetaInf = true;  // default extraction excludes META-INF/

    /// Whether the library applies in the given context.
    bool applies(const RuleContext& ctx) const { return Rule::evaluate(rules, ctx); }
    /// Classifier needed for the current OS (empty = plain artifact).
    QString nativesClassifier(const QString& os) const;
    /// Download info for the plain artifact (or natives variant).
    DownloadInfo downloadFor(const QString& os) const;
    /// Relative path under the libraries dir.
    QString storagePath() const;
};

/// One conditional argument (game or jvm).
struct Arg {
    QString value;            // single string form
    QStringList values;       // list form
    QJsonArray rules;
    bool applies(const RuleContext& ctx) const { return Rule::evaluate(rules, ctx); }
};

struct AssetIndexRef {
    QString id;
    QString url;
    QString sha1;
    qint64 size = 0;
    qint64 totalSize = 0;
    bool valid() const { return !id.isEmpty() && !url.isEmpty(); }
};

/// A parsed Mojang version JSON — also used as the patch form for components
/// (Fabric/Forge/etc. emit the same schema with inheritsFrom).
struct VersionFile {
    QString id;
    QString type;             // release/snapshot/old_beta/old_alpha/modifications...
    QString time;             // ISO strings, kept verbatim
    QString releaseTime;
    QString mainClass;
    QString inheritsFrom;     // patch chains onto a parent
    QString jarOverride;      // "jar" field (some patches redirect the client jar)
    QString assetsId;         // legacy "assets" field
    AssetIndexRef assetIndex;
    QList<Library> libraries;
    QList<Arg> gameArgs;      // arguments.game (modern)
    QList<Arg> jvmArgs;       // arguments.jvm (modern)
    QString minecraftArguments;  // legacy single-string game args
    int javaMajor = 0;        // javaVersion.majorVersion (0 = unspecified)
    DownloadInfo clientDownload;    // downloads.client
    QString loggingArgument;        // -Dlog4j.configurationFile=...
    DownloadInfo loggingFile;
    QString loggingFileId;
    QStringList tweakers;     // "+tweakers" style additions (Forge legacy / LiteLoader)

    bool hasAssetsIndex() const { return assetIndex.valid() || !assetsId.isEmpty(); }

    /// Defensive parse — never throws; parseError is set when the document is unusable.
    static std::optional<VersionFile> parse(const QByteArray& json, QString* parseError = nullptr);
    static std::optional<VersionFile> parse(const QJsonObject& obj, QString* parseError = nullptr);

    /// Merge a patch INTO this file (Prism-style component composition):
    /// libraries are appended (later patch wins on same name), args appended,
    /// scalar overrides applied when the patch provides them.
    void applyPatch(const VersionFile& patch);
};

}  // namespace OpenBlock::Minecraft
