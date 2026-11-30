// core/Settings.cpp
#include "Settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include "AppConfig.h"
#include "FileSystem.h"
#include "Paths.h"

namespace OpenBlock {

const char* Defaults::kUserAgentBase = "OpenBlockLauncher";

namespace {

// Ordered migration list: entry N migrates schema N -> N+1.
// Each returns true on success.
using Migration = bool (*)(QJsonObject&);

bool migrate0to1(QJsonObject& data) {
    // 0 -> 1: "memory" object flattened into min/max MiB keys.
    if (data.contains(u"memory") && data.value(u"memory").isObject()) {
        const QJsonObject mem = data.value(u"memory").toObject();
        if (mem.contains(u"min")) data.insert(u"minecraft/ram/min", mem.value(u"min"));
        if (mem.contains(u"max")) data.insert(u"minecraft/ram/max", mem.value(u"max"));
        data.remove(u"memory");
    }
    return true;
}

bool migrate1to2(QJsonObject& data) {
    // 1 -> 2: rename "offlineMode" to "network/forceOfflineMode".
    if (data.contains(u"offlineMode")) {
        data.insert(u"network/forceOfflineMode", data.value(u"offlineMode"));
        data.remove(u"offlineMode");
    }
    return true;
}

const Migration kMigrations[] = {migrate0to1, migrate1to2};

QJsonValue toJsonValue(const QVariant& v) {
    switch (v.typeId()) {
        case QMetaType::Bool: return v.toBool();
        case QMetaType::Int:
        case QMetaType::LongLong: return v.toLongLong();
        case QMetaType::Double: return v.toDouble();
        case QMetaType::QString: return v.toString();
        case QMetaType::QStringList: {
            QJsonArray arr;
            for (const QString& s : v.toStringList()) arr.append(s);
            return arr;
        }
        case QMetaType::QVariantMap: {
            QJsonObject obj;
            const QVariantMap map = v.toMap();
            for (auto it = map.begin(); it != map.end(); ++it) obj.insert(it.key(), toJsonValue(it.value()));
            return obj;
        }
        default:
            if (v.canConvert<QString>()) return v.toString();
            return QJsonValue();
    }
}

}  // namespace

Settings::Settings(const QString& filePath, Settings* parent, QObject* parentObj)
    : QObject(parentObj ? parentObj : parent), m_filePath(filePath), m_parent(parent) {}

bool Settings::has(const QString& key) const {
    if (m_data.contains(key) && m_data.value(key) != QJsonValue::Null) return true;
    return m_parent && m_parent->has(key);
}

QVariant Settings::lookupLocal(const QString& key) const {
    const QJsonValue v = m_data.value(key);
    if (v.isBool()) return v.toBool();
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d == int(d) && QString::number(d).size() <= 19) {
            if (d >= -2147483648.0 && d <= 2147483647.0) return int(d);
            return qint64(d);
        }
        return d;
    }
    if (v.isString()) return v.toString();
    if (v.isArray()) {
        QStringList list;
        for (const QJsonValue& e : v.toArray()) {
            if (e.isString()) list << e.toString();
        }
        return list;
    }
    if (v.isObject()) {
        QVariantMap map;
        const QJsonObject obj = v.toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it)
            map.insert(it.key(), QVariant(it.value().toVariant()));
        return map;
    }
    return {};
}

bool Settings::getBool(const QString& key, bool def) const {
    if (m_data.contains(key)) {
        const QJsonValue v = m_data.value(key);
        if (v.isBool()) return v.toBool();
        if (v.isDouble()) return v.toDouble() != 0;
        if (v.isString()) return v.toString() == u"true" || v.toString() == u"1";
        return def;
    }
    return m_parent ? m_parent->getBool(key, def) : def;
}

int Settings::getInt(const QString& key, int def) const {
    if (m_data.contains(key)) {
        const QJsonValue v = m_data.value(key);
        if (v.isDouble()) return int(v.toDouble());
        if (v.isString()) {
            bool ok = false;
            const int n = v.toString().toInt(&ok);
            return ok ? n : def;
        }
        return def;
    }
    return m_parent ? m_parent->getInt(key, def) : def;
}

qint64 Settings::getInt64(const QString& key, qint64 def) const {
    if (m_data.contains(key)) {
        const QJsonValue v = m_data.value(key);
        if (v.isDouble()) return qint64(v.toDouble());
        if (v.isString()) {
            bool ok = false;
            const qint64 n = v.toString().toLongLong(&ok);
            return ok ? n : def;
        }
        return def;
    }
    return m_parent ? m_parent->getInt64(key, def) : def;
}

double Settings::getDouble(const QString& key, double def) const {
    if (m_data.contains(key)) {
        const QJsonValue v = m_data.value(key);
        if (v.isDouble()) return v.toDouble();
        if (v.isString()) {
            bool ok = false;
            const double d = v.toString().toDouble(&ok);
            return ok ? d : def;
        }
        return def;
    }
    return m_parent ? m_parent->getDouble(key, def) : def;
}

QString Settings::getString(const QString& key, const QString& def) const {
    if (m_data.contains(key)) {
        const QJsonValue v = m_data.value(key);
        if (v.isString()) return v.toString();
        if (v.isBool() || v.isDouble()) return v.toVariant().toString();
        return def;
    }
    return m_parent ? m_parent->getString(key, def) : def;
}

QStringList Settings::getStringList(const QString& key) const {
    if (m_data.contains(key) && m_data.value(key).isArray()) {
        QStringList list;
        for (const QJsonValue& e : m_data.value(key).toArray()) list << e.toString();
        return list;
    }
    return m_parent ? m_parent->getStringList(key) : QStringList();
}

QVariantMap Settings::getMap(const QString& key) const {
    QVariant local;
    if (m_data.contains(key)) {
        QVariant v = lookupLocal(key);
        if (v.canConvert<QVariantMap>()) local = v;
    }
    if (local.isValid() && !local.toMap().isEmpty()) return local.toMap();
    return m_parent ? m_parent->getMap(key) : QVariantMap();
}

void Settings::set(const QString& key, const QVariant& value) {
    m_data.insert(key, toJsonValue(value));
    m_dirty = true;
    Q_EMIT settingChanged(key, value);
}

void Settings::remove(const QString& key) {
    if (!m_data.contains(key)) return;
    m_data.remove(key);
    m_dirty = true;
    Q_EMIT settingRemoved(key);
}

int Settings::schemaVersion() const {
    return m_data.contains(u"schemaVersion")
               ? m_data.value(u"schemaVersion").toInt(0)
               : 0;
}

bool Settings::load(QString* error) {
    if (m_filePath.isEmpty()) return true;
    if (!FS::isFile(m_filePath)) {
        m_data = QJsonObject();
        m_data.insert(u"schemaVersion", OpenBlock::SettingsSchemaVersion);
        m_dirty = true;
        return true;  // fresh install
    }
    QString err;
    const QByteArray raw = FS::readBinaryFile(m_filePath);
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    if (doc.isNull() || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("Settings file %1 is corrupt: %2")
                         .arg(m_filePath, parseError.errorString());
        // Defensive: keep defaults, do not crash. Back the corrupt file up.
        FS::atomicCopy(m_filePath, m_filePath + QStringLiteral(".corrupt"), nullptr);
        m_data = QJsonObject();
        m_data.insert(u"schemaVersion", OpenBlock::SettingsSchemaVersion);
        return false;
    }
    m_data = doc.object();
    migrate();
    m_dirty = true;  // persist post-migration state
    return true;
}

void Settings::migrate() {
    int v = schemaVersion();
    if (v >= OpenBlock::SettingsSchemaVersion) return;
    const int total = int(sizeof(kMigrations) / sizeof(kMigrations[0]));
    while (v < total && v < OpenBlock::SettingsSchemaVersion) {
        QJsonObject copy = m_data;
        if (kMigrations[v](copy)) {
            m_data = copy;
            ++v;
        } else {
            break;  // defensive: stop at first failed migration, keep current state
        }
    }
    m_data.insert(u"schemaVersion", v);
}

bool Settings::save(QString* error) {
    if (m_filePath.isEmpty()) return true;
    m_data.insert(u"schemaVersion", schemaVersion() > OpenBlock::SettingsSchemaVersion
                                        ? schemaVersion()
                                        : OpenBlock::SettingsSchemaVersion);
    QJsonDocument doc(m_data);
    if (!FS::atomicWrite(m_filePath, doc.toJson(QJsonDocument::Indented), error)) return false;
    m_dirty = false;
    return true;
}

QVariantMap Settings::effectiveValues() const {
    QVariantMap out = m_parent ? m_parent->effectiveValues() : QVariantMap();
    for (auto it = m_data.begin(); it != m_data.end(); ++it) {
        out.insert(it.key(), it.value().toVariant());
    }
    return out;
}

}  // namespace OpenBlock
