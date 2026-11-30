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
