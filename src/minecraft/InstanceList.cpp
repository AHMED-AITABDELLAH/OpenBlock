// minecraft/InstanceList.cpp
#include "InstanceList.h"

#include "../core/FileSystem.h"
#include "../core/Logging.h"
#include "../core/Paths.h"

#include <QDateTime>
#include <QDir>
#include <QJsonDocument>

#include "../core/Json.h"

namespace OpenBlock::Minecraft {

InstanceList::InstanceList(QObject* parent) : QObject(parent) {}

void InstanceList::load() {
    refreshInternal();
    Q_EMIT instancesChanged();
}

void InstanceList::refreshInternal() {
    qDeleteAll(m_instances);
    m_instances.clear();
    const auto dirs = FS::listDirectory(Paths::instancesDir(), {}, true, false);
    for (const auto& entry : dirs) {
        auto inst = std::make_unique<Instance>(entry.path);
        if (!inst->isValid()) continue;  // stray folder without instance.json
        m_instances.push_back(inst.release());
    }
}

Instance* InstanceList::create(const QString& folderName, const QString& mcVersionId,
                               const QString& displayName, QString* error) {
    Instance::createNew(folderName, mcVersionId, displayName, error);
    if (error && !error->isEmpty()) return nullptr;
    refreshInternal();
    Q_EMIT instancesChanged();
    Q_EMIT instanceAdded(folderName);
    return instanceByFolderName(folderName);
}

bool InstanceList::remove(const QString& folderName, QString* error) {
    const QString path = Paths::instanceDir(folderName);
    if (!FS::isDirectory(path)) {
        if (error) *error = QStringLiteral("No such instance");
        return false;
    }
    if (!Instance::removeInstance(path)) {
        if (error) *error = QStringLiteral("Could not delete the instance folder");
        return false;
    }
    refreshInternal();
    Q_EMIT instancesChanged();
    Q_EMIT instanceRemoved(folderName);
    OBLOG_INFO("instances", QStringLiteral("Removed instance %1").arg(folderName));
    return true;
}

bool InstanceList::duplicate(const QString& folderName, const QString& newFolderName,
                             QString* error) {
    const QString from = Paths::instanceDir(folderName);
    if (!Instance::copyInstance(from, newFolderName, error)) return false;
    // Update metadata: new name, reset play time.
    const QString metaPath =
        Paths::instanceDir(newFolderName) + QStringLiteral("/instance.json");
    QJsonObject meta = Json::parseObject(FS::readBinaryFile(metaPath));
    meta.insert(u"name", newFolderName);
    meta.insert(u"totalPlayTimeSeconds", 0);
    meta.insert(u"lastPlayed", 0);
    FS::atomicWrite(metaPath, QJsonDocument(meta).toJson(QJsonDocument::Indented));
    refreshInternal();
    Q_EMIT instancesChanged();
    return true;
}

bool InstanceList::rename(const QString& folderName, const QString& newFolderName,
                          QString* error) {
    const QString from = Paths::instanceDir(folderName);
    if (!Instance::renameInstance(from, newFolderName, error)) return false;
    refreshInternal();
    Q_EMIT instancesChanged();
    return true;
}

bool InstanceList::setGroup(const QString& folderName, const QString& group) {
    Instance* inst = instanceByFolderName(folderName);
    if (!inst) return false;
    inst->setGroup(group);
    return inst->saveMetadata();
}

QStringList InstanceList::groups() const {
    QSet<QString> set;
    for (Instance* inst : m_instances) {
        const QString g = inst->group();
        if (!g.isEmpty()) set.insert(g);
    }
    QStringList out = QStringList(set.begin(), set.end());
    out.sort();
    return out;
}

Instance* InstanceList::instanceAt(int index) {
    if (index < 0 || index >= m_instances.size()) return nullptr;
    return m_instances[index];
}

Instance* InstanceList::instanceByFolderName(const QString& folderName) {
    for (Instance* inst : m_instances) {
        if (inst->folderName() == folderName) return inst;
    }
    return nullptr;
}

qint64 InstanceList::totalPlayTimeSeconds() const {
    qint64 total = 0;
    for (Instance* inst : m_instances) total += inst->totalPlayTimeSeconds();
    return total;
}

}  // namespace OpenBlock::Minecraft
