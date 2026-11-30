// core/Settings.h — JSON settings with schema versioning, migrations and child overrides.
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVariant>

class QJsonObject;

namespace OpenBlock {

/// A store of settings persisted as human-readable JSON with a `schemaVersion`.
/// A child store falls back to its parent for keys it does not set — this is how
/// per-instance settings override the global ones.
class Settings : public QObject {
    Q_OBJECT
   public:
    /// global = load/create Paths::settingsFile(); child = in-memory overrides
    /// (child stores save through their parent's `childData` section or a file).
    explicit Settings(const QString& filePath, Settings* parent = nullptr,
                      QObject* parentObj = nullptr);
    ~Settings() override = default;

    // ---- typed access -------------------------------------------------------
    bool has(const QString& key) const;  // includes parent fallback
    bool getBool(const QString& key, bool def = false) const;
    int getInt(const QString& key, int def = 0) const;
    qint64 getInt64(const QString& key, qint64 def = 0) const;
    double getDouble(const QString& key, double def = 0.0) const;
    QString getString(const QString& key, const QString& def = {}) const;
    QStringList getStringList(const QString& key) const;
    QVariantMap getMap(const QString& key) const;

    void set(const QString& key, const QVariant& value);
    void remove(const QString& key);

    // ---- persistence --------------------------------------------------------
    bool save(QString* error = nullptr);
    bool load(QString* error = nullptr);
    int schemaVersion() const;

    /// Debug/human dump of the effective (merged) values.
    QVariantMap effectiveValues() const;

   Q_SIGNALS:
    void settingChanged(const QString& key, const QVariant& value);
    void settingRemoved(const QString& key);

   private:
    QVariant lookupLocal(const QString& key) const;
    void migrate();

    QString m_filePath;
    Settings* m_parent = nullptr;
    QJsonObject m_data;
    bool m_dirty = false;
};

/// Known default values (single source for the settings UI).
struct Defaults {
    static constexpr int kConcurrentDownloads = 10;
    static constexpr int kNetworkTimeoutMs = 15000;
    static constexpr int kNetworkRetries = 3;
    static const char* kUserAgentBase;
};

}  // namespace OpenBlock
