// core/Json.h — defensive JSON helpers: all remote/config JSON goes through these.
// Never crash on malformed data; return typed values with defaults and error collection.
#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace OpenBlock::Json {

inline bool getBool(const QJsonObject& obj, const char* key, bool def = false) {
    const QJsonValue v = obj.value(QLatin1String(key));
    if (v.isBool()) return v.toBool();
    if (v.isDouble()) return v.toDouble() != 0;
    if (v.isString()) return v.toString() == u"true";
    return def;
}

inline int getInt(const QJsonObject& obj, const char* key, int def = 0) {
    const QJsonValue v = obj.value(QLatin1String(key));
    if (v.isDouble()) return int(v.toDouble());
    if (v.isString()) {
        bool ok = false;
        const int n = v.toString().toInt(&ok);
        if (ok) return n;
    }
    return def;
}

inline qint64 getInt64(const QJsonObject& obj, const char* key, qint64 def = 0) {
    const QJsonValue v = obj.value(QLatin1String(key));
    if (v.isDouble()) return qint64(v.toDouble());
    if (v.isString()) {
        bool ok = false;
        const qint64 n = v.toString().toLongLong(&ok);
        if (ok) return n;
    }
    return def;
}

inline double getDouble(const QJsonObject& obj, const char* key, double def = 0.0) {
    const QJsonValue v = obj.value(QLatin1String(key));
    if (v.isDouble()) return v.toDouble();
    return def;
}

inline QString getString(const QJsonObject& obj, const char* key, const QString& def = {}) {
    const QJsonValue v = obj.value(QLatin1String(key));
    if (v.isString()) return v.toString();
    if (v.isDouble()) return QString::number(v.toDouble());
    return def;
}

inline QStringList getStringList(const QJsonObject& obj, const char* key) {
    QStringList out;
    const QJsonValue v = obj.value(QLatin1String(key));
    if (v.isArray()) {
        for (const QJsonValue& e : v.toArray()) out << e.toString();
    } else if (v.isString()) {
        out << v.toString();
    }
    return out;
}

inline QJsonObject getObject(const QJsonObject& obj, const char* key) {
    return obj.value(QLatin1String(key)).toObject();
}

inline QJsonArray getArray(const QJsonObject& obj, const char* key) {
    return obj.value(QLatin1String(key)).toArray();
}

inline bool has(const QJsonObject& obj, const char* key) {
    return obj.contains(QLatin1String(key)) && !obj.value(QLatin1String(key)).isNull();
}

/// Parse a JSON document from bytes; returns nullopt-object on failure with error message.
inline QJsonDocument parseDocument(const QByteArray& bytes, QString* error = nullptr) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (doc.isNull()) {
        if (error) *error = QStringLiteral("JSON parse error at offset %1: %2")
                                .arg(err.offset)
                                .arg(err.errorString());
        return {};
    }
    return doc;
}

inline QJsonObject parseObject(const QByteArray& bytes, QString* error = nullptr) {
    const QJsonDocument doc = parseDocument(bytes, error);
    if (doc.isNull()) return {};
    if (!doc.isObject()) {
        if (error) *error = QStringLiteral("Expected a JSON object");
        return {};
    }
    return doc.object();
}

inline QJsonArray parseArray(const QByteArray& bytes, QString* error = nullptr) {
    const QJsonDocument doc = parseDocument(bytes, error);
    if (doc.isNull()) return {};
    if (!doc.isArray()) {
        if (error) *error = QStringLiteral("Expected a JSON array");
        return {};
    }
    return doc.array();
}

}  // namespace OpenBlock::Json
