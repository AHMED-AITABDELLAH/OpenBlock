// minecraft/Maven.h — Maven artifact coordinates ("group:artifact:version[:classifier]").
#pragma once

#include <QString>

namespace OpenBlock::Minecraft {

struct MavenKoordinate {
    QString group;
    QString artifact;
    QString version;
    QString classifier;  // e.g. "natives-linux"
    // Packaging extension, parsed from "version@ext" (e.g. "1.20.4-x@zip").
    // Empty = caller's default (".jar").
    QString extension;

    bool isValid() const { return !group.isEmpty() && !artifact.isEmpty() && !version.isEmpty(); }

    /// Parse "group:artifact:version[:classifier]"; returns invalid object on failure.
    static MavenKoordinate fromString(const QString& serialized);
    /// Serialized form "g:a:v[:c]".
    QString toString() const;

    /// Relative path inside a maven repository, e.g.
    /// "net/minecraft/client/1.20.4/client-1.20.4.jar". `extension` includes the dot.
    QString path(const QString& extension = QStringLiteral(".jar")) const;
};

}  // namespace OpenBlock::Minecraft
