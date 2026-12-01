// minecraft/Maven.cpp
#include "Maven.h"

#include <QStringList>

namespace OpenBlock::Minecraft {

MavenKoordinate MavenKoordinate::fromString(const QString& serialized) {
    MavenKoordinate k;
    const QStringList parts = serialized.split(u':');
    if (parts.size() < 3 || parts.size() > 4) return k;
    k.group = parts[0];
    k.artifact = parts[1];
    k.version = parts[2];
    if (parts.size() == 4) k.classifier = parts[3];
    // "version@ext" selects a non-jar packaging (e.g. mcp_config ...@zip):
    // the extension goes to the file name, not the version directory.
    const int at = int(k.version.indexOf(u'@'));
    if (at > 0) {
        k.extension = u'.' + k.version.mid(at + 1);
        k.version = k.version.left(at);
    }
    // The classifier carries the same "@ext" form in Forge install profiles
    // (e.g. "...:mcp_config:1.20.4-...:mappings@tsrg") — parse it identically
    // so path() yields "...-mappings.tsrg", not "...-mappings@tsrg.jar".
    if (!k.classifier.isEmpty()) {
        const int cat = int(k.classifier.indexOf(u'@'));
        if (cat > 0) {
            k.extension = u'.' + k.classifier.mid(cat + 1);
            k.classifier = k.classifier.left(cat);
        }
    }
    return k;
}

QString MavenKoordinate::toString() const {
    QString s = group + u':' + artifact + u':' + version;
    if (!classifier.isEmpty()) s += u':' + classifier;
    return s;
}

QString MavenKoordinate::path(const QString& extension) const {
    if (!isValid()) return {};
    QString p = group;
    p.replace(u'.', u'/');
    p += u'/' + artifact + u'/' + version + u'/' + artifact + u'-' + version;
    if (!classifier.isEmpty()) p += u'-' + classifier;
    p += this->extension.isEmpty() ? extension : this->extension;
    return p;
}

}  // namespace OpenBlock::Minecraft
