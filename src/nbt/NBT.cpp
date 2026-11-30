// nbt/NBT.cpp
#include "NBT.h"

#include <zlib.h>

namespace OpenBlock::NBT {

namespace {

qint16 rd16(const quint8*& c, const quint8* end) {
    if (c + 2 > end) return 0;
    const qint16 v = qint16((quint16(c[0]) << 8) | quint16(c[1]));
    c += 2;
    return v;
}

qint32 rd32(const quint8*& c, const quint8* end) {
    if (c + 4 > end) return 0;
    const qint32 v = (qint32(c[0]) << 24) | (qint32(c[1]) << 16) | (qint32(c[2]) << 8) |
                     qint32(c[3]);
    c += 4;
    return v;
}

qint64 rd64(const quint8*& c, const quint8* end) {
    if (c + 8 > end) return 0;
    qint64 v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | qint64(c[i]);
    c += 8;
    return v;
}

double rdDouble(const quint8*& c, const quint8* end) {
    const quint64 bits = quint64(rd64(c, end));
    double d;
    memcpy(&d, &bits, 8);
    return d;
}

float rdFloat(const quint8*& c, const quint8* end) {
    const quint32 bits = quint32(rd32(c, end));
    float f;
    memcpy(&f, &bits, 4);
    return f;
}

QString rdString(const quint8*& c, const quint8* end) {
    const qint16 len = rd16(c, end);
    if (len < 0 || c + len > end) return {};
    const QString s = QString::fromUtf8(reinterpret_cast<const char*>(c), len);
    c += len;
    return s;
}

/// Read the payload of `type` into `tag` (no type byte, no name).
bool readPayload(TagPtr tag, TagType type, const quint8*& c, const quint8* end) {
    tag->type = type;
    switch (type) {
        case TagType::Byte:
            if (c + 1 > end) return false;
            tag->byte = qint8(*c++);
            return true;
        case TagType::Short:
            if (c + 2 > end) return false;
            tag->shortVal = rd16(c, end);
            return true;
        case TagType::Int:
            if (c + 4 > end) return false;
            tag->intVal = rd32(c, end);
            return true;
        case TagType::Long:
            if (c + 8 > end) return false;
            tag->longVal = rd64(c, end);
            return true;
        case TagType::Float:
            if (c + 4 > end) return false;
            tag->doubleVal = rdFloat(c, end);
            return true;
        case TagType::Double:
            if (c + 8 > end) return false;
            tag->doubleVal = rdDouble(c, end);
            return true;
        case TagType::ByteArray: {
            if (c + 4 > end) return false;
            const qint32 len = rd32(c, end);
            if (len < 0 || c + len > end) return false;
            tag->bytes = QByteArray(reinterpret_cast<const char*>(c), len);
            c += len;
            return true;
        }
        case TagType::String:
            tag->string = rdString(c, end);
            return true;
        case TagType::List: {
            if (c + 5 > end) return false;
            const quint8 elemType = *c++;
            tag->listElementType = TagType(elemType);
            const qint32 count = rd32(c, end);
            if (count < 0 || count > 10000000) return false;
            for (qint32 i = 0; i < count; ++i) {
                auto item = TagPtr::create();
                if (!readPayload(item, TagType(elemType), c, end)) return false;
                tag->list.push_back(item);
            }
            return true;
        }
        case TagType::Compound: {
            for (;;) {
                if (c >= end) return false;
                const quint8 childType = *c++;
                if (TagType(childType) == TagType::End) return true;
                auto child = TagPtr::create();
                child->name = rdString(c, end);
                if (!readPayload(child, TagType(childType), c, end)) return false;
                tag->compound.insert(child->name, child);
            }
        }
        case TagType::IntArray: {
            if (c + 4 > end) return false;
            const qint32 len = rd32(c, end);
            if (len < 0 || c + len * 4 > end) return false;
            tag->bytes = QByteArray(reinterpret_cast<const char*>(c), len * 4);
            c += len * 4;
            return true;
        }
        case TagType::LongArray: {
            if (c + 4 > end) return false;
            const qint32 len = rd32(c, end);
            if (len < 0 || c + len * 8 > end) return false;
            tag->bytes = QByteArray(reinterpret_cast<const char*>(c), len * 8);
            c += len * 8;
            return true;
        }
        default:
            return false;
    }
}

QByteArray gunzip(const QByteArray& data) {
    QByteArray out;
    z_stream zs{};
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) return {};
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.constData()));
    zs.avail_in = uInt(data.size());
    QByteArray buf(65536, 0);
    int ret = Z_OK;
    do {
        zs.next_out = reinterpret_cast<Bytef*>(buf.data());
        zs.avail_out = uInt(buf.size());
        ret = inflate(&zs, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR) {
            inflateEnd(&zs);
            return {};
        }
        out += buf.left(int(buf.size() - zs.avail_out));
    } while (ret != Z_STREAM_END && zs.avail_in > 0);
    inflateEnd(&zs);
    return ret == Z_STREAM_END ? out : QByteArray();
}

QByteArray gzip(const QByteArray& raw) {
    z_stream zs{};
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8,
                     Z_DEFAULT_STRATEGY) != Z_OK)
        return {};
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(raw.constData()));
    zs.avail_in = uInt(raw.size());
    QByteArray out;
    QByteArray buf(65536, 0);
    int ret;
    // Push input, then finish (Z_NO_FLUSH alone never reaches Z_STREAM_END).
    do {
        zs.next_out = reinterpret_cast<Bytef*>(buf.data());
        zs.avail_out = uInt(buf.size());
        ret = deflate(&zs, zs.avail_in > 0 ? Z_NO_FLUSH : Z_FINISH);
        out += buf.left(int(buf.size() - zs.avail_out));
    } while (ret != Z_STREAM_END);
    deflateEnd(&zs);
    return out;
}

// ---- writer ---------------------------------------------------------------
void wr16(QByteArray& out, qint16 v) {
    out += char(v >> 8);
    out += char(v & 0xff);
}

void wr32(QByteArray& out, qint32 v) {
    out += char(v >> 24);
    out += char(v >> 16);
    out += char(v >> 8);
    out += char(v & 0xff);
}

void wr64(QByteArray& out, qint64 v) {
    for (int i = 7; i >= 0; --i) out += char(v >> (8 * i));
}

void wrString(QByteArray& out, const QString& s) {
    const QByteArray utf8 = s.toUtf8();
    wr16(out, qint16(utf8.size()));
    out += utf8;
}

void writePayload(QByteArray& out, TagPtr tag) {
    switch (tag->type) {
        case TagType::Byte: out += char(tag->byte); break;
        case TagType::Short: wr16(out, tag->shortVal); break;
        case TagType::Int: wr32(out, tag->intVal); break;
        case TagType::Long: wr64(out, tag->longVal); break;
        case TagType::Float: {
            quint32 bits;
            const float f = float(tag->doubleVal);
            memcpy(&bits, &f, 4);
            wr32(out, qint32(bits));
            break;
        }
        case TagType::Double: {
            quint64 bits;
            const double d = tag->doubleVal;
            memcpy(&bits, &d, 8);
            wr64(out, qint64(bits));
            break;
        }
        case TagType::ByteArray:
            wr32(out, qint32(tag->bytes.size()));
            out += tag->bytes;
            break;
        case TagType::String: wrString(out, tag->string); break;
        case TagType::List:
            out += char(tag->listElementType);
            wr32(out, qint32(tag->list.size()));
            for (const TagPtr& item : tag->list) writePayload(out, item);
            break;
        case TagType::Compound:
            for (auto it = tag->compound.begin(); it != tag->compound.end(); ++it) {
                out += char(it.value()->type);
                wrString(out, it.key());
                writePayload(out, it.value());
            }
            out += char(TagType::End);
            break;
        case TagType::IntArray:
        case TagType::LongArray:
            wr32(out, qint32(tag->bytes.size() / (tag->type == TagType::IntArray ? 4 : 8)));
            out += tag->bytes;
            break;
        default:
            break;
    }
}

}  // namespace

// ------------------------------------------------------------------ reader --
TagPtr Reader::parse(const QByteArray& data) {
    if (data.size() < 3) return nullptr;
    const quint8* cursor = reinterpret_cast<const quint8*>(data.constData());
    const quint8* end = cursor + data.size();
    const quint8 rootType = *cursor++;
    if (TagType(rootType) != TagType::Compound) return nullptr;
    auto root = TagPtr::create();
    root->name = rdString(cursor, end);
    if (!readPayload(root, TagType::Compound, cursor, end)) return nullptr;
    return root;
}

TagPtr Reader::parseGzip(const QByteArray& data) {
    const QByteArray raw = gunzip(data);
    if (raw.isEmpty()) return nullptr;
    return parse(raw);
}

// ------------------------------------------------------------------ writer --
void Writer::writeTag(QByteArray& out, const QString& name, TagPtr tag) {
    if (!tag) return;
    out += char(tag->type);
    wrString(out, name);
    writePayload(out, tag);
}

QByteArray Writer::write(const QString& rootName, TagPtr root) {
    QByteArray out;
    out += char(TagType::Compound);
    wrString(out, rootName);
    if (root && root->type == TagType::Compound) {
        for (auto it = root->compound.begin(); it != root->compound.end(); ++it) {
            writeTag(out, it.key(), it.value());
        }
    }
    out += char(TagType::End);
    return out;
}

QByteArray Writer::writeGzip(const QString& rootName, TagPtr root) {
    return gzip(write(rootName, root));
}

TagPtr Writer::str(const QString& value) {
    auto t = TagPtr::create();
    t->type = TagType::String;
    t->string = value;
    return t;
}

TagPtr Writer::integer(qint32 v) {
    auto t = TagPtr::create();
    t->type = TagType::Int;
    t->intVal = v;
    return t;
}

TagPtr Writer::longValue(qint64 v) {
    auto t = TagPtr::create();
    t->type = TagType::Long;
    t->longVal = v;
    return t;
}

TagPtr Writer::makeCompound() {
    auto t = TagPtr::create();
    t->type = TagType::Compound;
    return t;
}

}  // namespace OpenBlock::NBT
