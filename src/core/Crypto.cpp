// core/Crypto.cpp
#include "Crypto.h"

#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QRegularExpression>

namespace OpenBlock::Crypto {

// ---------------------------------------------------------------- SHA-256 --
namespace {

constexpr quint32 kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
    0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
    0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
    0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
    0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
    0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
    0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
    0xc67178f2};

inline quint32 rotr(quint32 x, quint32 n) { return (x >> n) | (x << (32 - n)); }

struct Sha256Ctx {
    quint32 h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    quint8 buf[64];
    size_t bufLen = 0;
    quint64 totalLen = 0;

    void compress(const quint8* block) {
        quint32 w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (quint32(block[4 * i]) << 24) | (quint32(block[4 * i + 1]) << 16) |
                   (quint32(block[4 * i + 2]) << 8) | quint32(block[4 * i + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const quint32 s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const quint32 s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        quint32 a = h[0], b = h[1], c = h[2], d = h[3];
        quint32 e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const quint32 S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const quint32 ch = (e & f) ^ (~e & g);
            const quint32 t1 = hh + S1 + ch + kK[i] + w[i];
            const quint32 S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const quint32 maj = (a & b) ^ (a & c) ^ (b & c);
            const quint32 t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    void update(const quint8* data, size_t len) {
        totalLen += len;
        while (len > 0) {
            const size_t take = qMin(len, size_t(64 - bufLen));
            memcpy(buf + bufLen, data, take);
            bufLen += take;
            data += take;
            len -= take;
            if (bufLen == 64) {
                compress(buf);
                bufLen = 0;
            }
        }
    }

    QByteArray final() {
        const quint64 bitLen = totalLen * 8;
        quint8 pad = 0x80;
        update(&pad, 1);
        const quint8 zero = 0;
        while (bufLen != 56) update(&zero, 1);
        quint8 lenBytes[8];
        for (int i = 0; i < 8; ++i) lenBytes[i] = quint8(bitLen >> (56 - 8 * i));
        update(lenBytes, 8);
        QByteArray out(32, 0);
        for (int i = 0; i < 8; ++i) {
            out[4 * i] = char(h[i] >> 24);
            out[4 * i + 1] = char(h[i] >> 16);
            out[4 * i + 2] = char(h[i] >> 8);
            out[4 * i + 3] = char(h[i]);
        }
        return out;
    }
};

}  // namespace

QByteArray sha256(const QByteArray& data) {
    Sha256Ctx ctx;
    ctx.update(reinterpret_cast<const quint8*>(data.constData()), size_t(data.size()));
    return ctx.final();
}

QByteArray hmacSha256(const QByteArray& key, const QByteArray& data) {
    QByteArray k = key;
    if (k.size() > 64) k = sha256(k);
    k += QByteArray(64 - k.size(), 0);
    QByteArray ipad(64, 0), opad(64, 0);
    for (int i = 0; i < 64; ++i) {
        ipad[i] = k[i] ^ 0x36;
        opad[i] = k[i] ^ 0x5c;
    }
    return sha256(opad + sha256(ipad + data));
}

QByteArray pbkdf2Sha256(const QByteArray& password, const QByteArray& salt, int iterations,
                        int dkLen) {
    QByteArray dk;
    const quint32 blockCount = quint32((dkLen + 31) / 32);
    for (quint32 block = 1; block <= blockCount; ++block) {
        QByteArray blockBytes(4, 0);
        blockBytes[0] = char((block >> 24) & 0xff);
        blockBytes[1] = char((block >> 16) & 0xff);
        blockBytes[2] = char((block >> 8) & 0xff);
        blockBytes[3] = char(block & 0xff);
        QByteArray u = hmacSha256(password, salt + blockBytes);
        QByteArray t = u;
        for (int i = 1; i < iterations; ++i) {
            u = hmacSha256(password, u);
            for (int j = 0; j < 32; ++j) t[j] = char(t[j] ^ u[j]);
        }
        dk += t;
    }
    return dk.left(dkLen);
}

// ------------------------------------------------------- ChaCha20-Poly1305 --
namespace {

struct ChaChaState {
    quint32 s[16];
};

inline quint32 rotl(quint32 v, int n) { return (v << n) | (v >> (32 - n)); }

inline void quarterRound(quint32& a, quint32& b, quint32& c, quint32& d) {
    a += b; d ^= a; d = rotl(d, 16);
    c += d; b ^= c; b = rotl(b, 12);
    a += b; d ^= a; d = rotl(d, 8);
    c += d; b ^= c; b = rotl(b, 7);
}

ChaChaState chachaBlock(const quint32 key[8], const quint32 nonce[3], quint32 counter) {
    ChaChaState st;
    st.s[0] = 0x61707865; st.s[1] = 0x3320646e; st.s[2] = 0x79622d32; st.s[3] = 0x6b206574;
    for (int i = 0; i < 8; ++i) st.s[4 + i] = key[i];
    st.s[12] = counter;
    st.s[13] = nonce[0];
    st.s[14] = nonce[1];
    st.s[15] = nonce[2];
    ChaChaState working = st;
    for (int round = 0; round < 10; ++round) {
        quarterRound(working.s[0], working.s[4], working.s[8], working.s[12]);
        quarterRound(working.s[1], working.s[5], working.s[9], working.s[13]);
        quarterRound(working.s[2], working.s[6], working.s[10], working.s[14]);
        quarterRound(working.s[3], working.s[7], working.s[11], working.s[15]);
        quarterRound(working.s[0], working.s[5], working.s[10], working.s[15]);
        quarterRound(working.s[1], working.s[6], working.s[11], working.s[12]);
        quarterRound(working.s[2], working.s[7], working.s[8], working.s[13]);
        quarterRound(working.s[3], working.s[4], working.s[9], working.s[14]);
    }
    for (int i = 0; i < 16; ++i) working.s[i] += st.s[i];
    return working;
}

QByteArray chacha20(const QByteArray& key32, const QByteArray& nonce12, const QByteArray& data,
                    quint32 initialCounter) {
    quint32 key[8], nonce[3];
    memcpy(key, key32.constData(), 32);
    memcpy(nonce, nonce12.constData(), 12);
    QByteArray out(data.size(), 0);
    const uchar* in = reinterpret_cast<const uchar*>(data.constData());
    uchar* dst = reinterpret_cast<uchar*>(out.data());
    size_t off = 0;
    quint32 counter = initialCounter;
    while (off < size_t(data.size())) {
        const ChaChaState block = chachaBlock(key, nonce, counter++);
        const quint8* ks = reinterpret_cast<const quint8*>(block.s);
        const size_t take = qMin(size_t(64), size_t(data.size()) - off);
        for (size_t i = 0; i < take; ++i) dst[off + i] = in[off + i] ^ ks[i];
        off += take;
    }
    return out;
}

quint32 readLE32(const QByteArray& d, qsizetype off) {
    return quint32(uchar(d[off])) | (quint32(uchar(d[off + 1])) << 8) |
           (quint32(uchar(d[off + 2])) << 16) | (quint32(uchar(d[off + 3])) << 24);
}

void poly1305(const QByteArray& key16, const QByteArray& msg, QByteArray& tag16) {
    // Simple big-number-free implementation via 26-bit limbs (poly1305-donna style).
    quint32 r[5], h[5] = {0, 0, 0, 0, 0}, pad[4];
    quint32 rCopy[5];

    auto u8to32 = [](const uchar* p) {
        return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
    };
    const uchar* kp = reinterpret_cast<const uchar*>(key16.constData());
    r[0] = (u8to32(kp + 0) >> 0) & 0x3ffffff;
    r[1] = (u8to32(kp + 3) >> 2) & 0x3ffff03;
    r[2] = (u8to32(kp + 6) >> 4) & 0x3ffc0ff;
    r[3] = (u8to32(kp + 9) >> 6) & 0x3f03fff;
    r[4] = (u8to32(kp + 12) >> 8) & 0x00fffff;
    for (int i = 0; i < 5; ++i) rCopy[i] = r[i];
    pad[0] = u8to32(kp + 16);
    pad[1] = u8to32(kp + 20);
    pad[2] = u8to32(kp + 24);
    pad[3] = u8to32(kp + 28);

    const uchar* m = reinterpret_cast<const uchar*>(msg.constData());
    size_t remaining = size_t(msg.size());
    size_t pos = 0;
    while (remaining > 0) {
        const size_t take = qMin(remaining, size_t(16));
        quint8 block[16] = {0};
        memcpy(block, m + pos, take);
        if (take < 16) block[take] = 1;  // partial block: the "1" byte after the message

        h[0] += (u8to32(block + 0) >> 0) & 0x3ffffff;
        h[1] += (u8to32(block + 3) >> 2) & 0x3ffffff;
        h[2] += (u8to32(block + 6) >> 4) & 0x3ffffff;
        h[3] += (u8to32(block + 9) >> 6) & 0x3ffffff;
        h[4] += (u8to32(block + 12) >> 8) & 0x3ffffff;
        if (take == 16) h[4] += quint32(1) << 24;  // full block: the 2^128 "1" bit

        // h *= r
        quint64 d0 = quint64(h[0]) * rCopy[0] + quint64(h[1]) * (rCopy[4] * 5) +
                     quint64(h[2]) * (rCopy[3] * 5) + quint64(h[3]) * (rCopy[2] * 5) +
                     quint64(h[4]) * (rCopy[1] * 5);
        quint64 d1 = quint64(h[0]) * rCopy[1] + quint64(h[1]) * rCopy[0] +
                     quint64(h[2]) * (rCopy[4] * 5) + quint64(h[3]) * (rCopy[3] * 5) +
                     quint64(h[4]) * (rCopy[2] * 5);
        quint64 d2 = quint64(h[0]) * rCopy[2] + quint64(h[1]) * rCopy[1] +
                     quint64(h[2]) * rCopy[0] + quint64(h[3]) * (rCopy[4] * 5) +
                     quint64(h[4]) * (rCopy[3] * 5);
        quint64 d3 = quint64(h[0]) * rCopy[3] + quint64(h[1]) * rCopy[2] +
                     quint64(h[2]) * rCopy[1] + quint64(h[3]) * rCopy[0] +
                     quint64(h[4]) * (rCopy[4] * 5);
        quint64 d4 = quint64(h[0]) * rCopy[4] + quint64(h[1]) * rCopy[3] +
                     quint64(h[2]) * rCopy[2] + quint64(h[3]) * rCopy[1] +
                     quint64(h[4]) * rCopy[0];

        quint32 c = quint32(d0 >> 26); h[0] = quint32(d0) & 0x3ffffff;
        d1 += c; c = quint32(d1 >> 26); h[1] = quint32(d1) & 0x3ffffff;
        d2 += c; c = quint32(d2 >> 26); h[2] = quint32(d2) & 0x3ffffff;
        d3 += c; c = quint32(d3 >> 26); h[3] = quint32(d3) & 0x3ffffff;
        d4 += c; c = quint32(d4 >> 26); h[4] = quint32(d4) & 0x3ffffff;
        h[0] += c * 5;
        c = h[0] >> 26; h[0] &= 0x3ffffff;
        h[1] += c;

        pos += take;
        remaining -= take;
    }

    // Final reduce + add pad; carry chain.
    quint32 carry = h[0] >> 26; h[0] &= 0x3ffffff;
    h[1] += carry; carry = h[1] >> 26; h[1] &= 0x3ffffff;
    h[2] += carry; carry = h[2] >> 26; h[2] &= 0x3ffffff;
    h[3] += carry; carry = h[3] >> 26; h[3] &= 0x3ffffff;
    h[4] += carry; carry = h[4] >> 26; h[4] &= 0x3ffffff;
    h[0] += carry * 5;
    carry = h[0] >> 26; h[0] &= 0x3ffffff;
    h[1] += carry;

    // Compute h + -p (sub 2^130-5) conditionally and add pad.
    quint32 g0 = h[0] + 5;
    quint32 g1 = h[1] + (g0 >> 26); g0 &= 0x3ffffff;
    quint32 g2 = h[2] + (g1 >> 26); g1 &= 0x3ffffff;
    quint32 g3 = h[3] + (g2 >> 26); g2 &= 0x3ffffff;
    quint32 g4 = h[4] + (g3 >> 26) - (1u << 26); g3 &= 0x3ffffff;

    // poly1305-donna select: if g4 wrapped (bit 31 set => h < p) keep h, else use g.
    quint32 mask = (g4 >> 31) ? 0u : 0xffffffffu;
    g4 &= ~mask;
    quint32 hmask = ~mask;
    const quint64 f0 = (h[0] & hmask) | (g0 & mask);
    const quint64 f1 = (h[1] & hmask) | (g1 & mask);
    const quint64 f2 = (h[2] & hmask) | (g2 & mask);
    const quint64 f3 = (h[3] & hmask) | (g3 & mask);
    const quint64 f4 = (h[4] & hmask) | (g4 & mask);

    // Assemble the 130-bit accumulator (26-bit limbs) into two 64-bit words and add
    // the 128-bit pad value s (little-endian), i.e. tag = (acc + s) mod 2^128.
    const quint64 accLo = f0 | (f1 << 26) | (f2 << 52);
    const quint64 accHi = (f2 >> 12) | (f3 << 14) | (f4 << 40);
    quint64 s0, s1;
    memcpy(&s0, key16.constData() + 16, 8);
    memcpy(&s1, key16.constData() + 24, 8);
    const quint64 outLo = accLo + s0;
    const quint64 outHi = accHi + s1 + (outLo < accLo ? 1u : 0u);  // top overflow = mod 2^128

    uchar* t = reinterpret_cast<uchar*>(tag16.data());
    memcpy(t, &outLo, 8);
    memcpy(t + 8, &outHi, 8);
}

/// Poly1305 "one-time key": first 32 bytes of the first ChaCha block.
QByteArray polyKeyGen(const QByteArray& key32, const QByteArray& nonce12) {
    quint32 key[8], nonce[3];
    memcpy(key, key32.constData(), 32);
    memcpy(nonce, nonce12.constData(), 12);
    const ChaChaState block = chachaBlock(key, nonce, 0);
    QByteArray out(32, 0);
    memcpy(out.data(), block.s, 32);
    return out;
}

}  // namespace

namespace {

QByteArray macInput(const QByteArray& cipher) {
    // RFC 8439: AAD || pad || ciphertext || pad || LE64(aad_len) || LE64(cipher_len)
    QByteArray macData = cipher;
    if (macData.size() % 16 != 0) macData += QByteArray(16 - macData.size() % 16, 0);
    const quint64 aadLen = 0;
    const quint64 cipherLen = quint64(cipher.size());
    for (int i = 0; i < 8; ++i) macData += char(aadLen >> (8 * i));
    for (int i = 0; i < 8; ++i) macData += char(cipherLen >> (8 * i));
    return macData;
}

}  // namespace

QByteArray aeadEncryptWithNonce(const QByteArray& key32, const QByteArray& nonce12,
                                const QByteArray& plaintext) {
    if (key32.size() != 32 || nonce12.size() != 12) return {};
    const QByteArray polyKey = polyKeyGen(key32, nonce12);
    const QByteArray cipher = chacha20(key32, nonce12, plaintext, 1);
    const QByteArray tag = [&] {
        QByteArray t(16, 0);
        poly1305(polyKey, macInput(cipher), t);
        return t;
    }();
    QByteArray blob;
    blob += nonce12;
    blob += cipher;
    blob += tag;
    return blob;
}

QByteArray aeadEncrypt(const QByteArray& key32, const QByteArray& plaintext) {
    if (key32.size() != 32) return {};
    QByteArray nonce(12, 0);
    for (int i = 0; i < 3; ++i) {
        const quint32 r = QRandomGenerator::system()->generate();
        memcpy(nonce.data() + 4 * i, &r, 4);
    }
    return aeadEncryptWithNonce(key32, nonce, plaintext);
}

QByteArray aeadDecrypt(const QByteArray& key32, const QByteArray& blob) {
    if (key32.size() != 32 || blob.size() < 12 + 16) return {};
    const QByteArray nonce = blob.left(12);
    const QByteArray cipher = blob.mid(12, blob.size() - 28);
    const QByteArray tag = blob.right(16);

    const QByteArray polyKey = polyKeyGen(key32, nonce);
    QByteArray expected(16, 0);
    poly1305(polyKey, macInput(cipher), expected);
    if (expected != tag) return {};  // authentication failed

    return chacha20(key32, nonce, cipher, 1);
}

// --------------------------------------------------------- offline identity --
QString offlineUuid(const QString& username) {
    const QByteArray digest =
        QCryptographicHash::hash(QStringLiteral("OfflinePlayer:%1").arg(username).toUtf8(),
                                 QCryptographicHash::Md5);
    QByteArray d = digest;
    // UUID v3: version nibble (byte 6 high) = 3, variant (byte 8) = IETF 10xx.
    d[6] = char((d[6] & 0x0f) | 0x30);
    d[8] = char((d[8] & 0x3f) | 0x80);
    const QString hex = QString::fromLatin1(d.toHex());
    // 8-4-4-4-12 layout; byte order is big-endian (matches Java UUID byte layout).
    const QString out = QStringLiteral("%1-%2-%3-%4-%5")
                            .arg(hex.mid(0, 8), hex.mid(8, 4), hex.mid(12, 4), hex.mid(16, 4),
                                 hex.mid(20, 12));
    return out.toLower();
}

bool isValidUsername(const QString& username) {
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_]{3,16}$"));
    return re.match(username).hasMatch();
}

QByteArray randomBytes(int count) {
    QByteArray out(count, 0);
    const quint32* end = reinterpret_cast<const quint32*>(out.constData());
    quint32* p = reinterpret_cast<quint32*>(out.data());
    while (p + 1 <= end) {
        *p++ = QRandomGenerator::system()->generate();
    }
    // Remainder bytes (count not a multiple of 4).
    const int written = int(reinterpret_cast<const char*>(p) - out.constData());
    for (int i = written; i < count; ++i) {
        out[i] = char(QRandomGenerator::system()->generate() >> 24);
    }
    return out;
}

}  // namespace OpenBlock::Crypto
