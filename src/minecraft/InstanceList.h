// minecraft/InstanceList.h — the model of all instances (scan, CRUD, groups).
#pragma once

#include "../minecraft/Instance.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

class QMimeData;

namespace OpenBlock::Minecraft {

class InstanceList : public QObject {
    Q_OBJECT
   public:
    explicit InstanceList(QObject* parent = nullptr);

    /// (Re)scan Paths::instancesDir(). Emits instancesChanged().
    void load();
    /// Create an instance folder for a version; runs ensureFolders + metadata.
    /// Returns a pointer into the list (nullptr on failure, error set).
    Instance* create(const QString& folderName, const QString& mcVersionId,
                     const QString& displayName, QString* error = nullptr);
    bool remove(const QString& folderName, QString* error = nullptr);
    bool duplicate(const QString& folderName, const QString& newFolderName,
                   QString* error = nullptr);
    bool rename(const QString& folderName, const QString& newFolderName,
                QString* error = nullptr);
    /// Move an instance to a group ("") removes it from any group. Saves metadata.
    bool setGroup(const QString& folderName, const QString& group);
    /// All distinct group names (sorted).
    QStringList groups() const;

    Instance* instanceAt(int index);
    Instance* instanceByFolderName(const QString& folderName);
    QList<Instance*> instances() const { return m_instances; }
    int count() const { return int(m_instances.size()); }

    /// Total play time across instances (for stats display).
    qint64 totalPlayTimeSeconds() const;

   Q_SIGNALS:
    void instancesChanged();
    void instanceAdded(const QString& folderName);
    void instanceRemoved(const QString& folderName);

   private:
    void refreshInternal();
    QList<Instance*> m_instances;
};

}  // namespace OpenBlock::Minecraft
