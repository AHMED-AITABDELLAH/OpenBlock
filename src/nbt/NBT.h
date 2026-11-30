// nbt/NBT.h — minimal NBT reader/writer (named binary tags, gzip support).
// Used for level.dat summaries, servers.dat editing and world metadata.
#pragma once

#include <QByteArray>
#include <QSharedPointer>
#include <QHash>
#include <QList>
#include <QString>

namespace OpenBlock::NBT {

enum class TagType : quint8 {
    End = 0,
    Byte = 1,
    Short = 2,
    Int = 3,
    Long = 4,
    Float = 5,
    Double = 6,
    ByteArray = 7,
    String = 8,
    List = 9,
    Compound = 10,
    IntArray = 11,
    LongArray = 12,
    Invalid = 255
};

struct Tag;
using TagPtr = QSharedPointer<Tag>;

struct Tag {
    TagType type = TagType::Invalid;
    QString name;
    // Payloads (one is active depending on type):
    qint8 byte = 0;
    qint16 shortVal = 0;
    qint32 intVal = 0;
    qint64 longVal = 0;
    double doubleVal = 0.0;
    QByteArray bytes;                    // ByteArray / IntArray / LongArray raw
    QString string;
    QList<TagPtr> list;                  // List items
    TagType listElementType = TagType::End;
    QHash<QString, TagPtr> compound;     // Compound entries

    bool isCompound() const { return type == TagType::Compound; }
    bool isList() const { return type == TagType::List; }
    TagPtr child(const QString& key) const { return compound.value(key); }
    qint64 asLong(qint64 def = 0) const {
        switch (type) {
            case TagType::Byte: return byte;
            case TagType::Short: return shortVal;
            case TagType::Int: return intVal;
            case TagType::Long: return longVal;
            default: return def;
        }
    }
    QString asString(const QString& def = QString()) const {
        return type == TagType::String ? string : def;
    }
    double asDouble(double def = 0) const { return type == TagType::Double ? doubleVal : def; }
};

class Reader {
   public:
    /// Parse raw (uncompressed) NBT data. Returns the root tag; null on failure.
    static TagPtr parse(const QByteArray& data);
    /// Parse gzip-compressed NBT (level.dat, servers.dat use this).
    static TagPtr parseGzip(const QByteArray& data);

};

class Writer {
   public:
    /// Serialize a root tag (compound) with a name (usually "").
    static QByteArray write(const QString& rootName, TagPtr root);
    static QByteArray writeGzip(const QString& rootName, TagPtr root);

    static void writeTag(QByteArray& out, const QString& name, TagPtr tag);

    // Factories for building payloads.
    static TagPtr str(const QString& value);
    static TagPtr integer(qint32 v);
    static TagPtr longValue(qint64 v);
    static TagPtr makeCompound();
};

}  // namespace OpenBlock::NBT
