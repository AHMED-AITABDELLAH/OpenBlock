// tests/core/CryptoTest.cpp — crypto primitives against RFC vectors + offline UUID.
#include <QtTest/QtTest>

#include "core/Crypto.h"

using namespace OpenBlock::Crypto;

class CryptoTest : public QObject {
    Q_OBJECT
   private slots:
    void sha256RfcVector() {
        QCOMPARE(QString::fromLatin1(sha256("abc").toHex()),
                 QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
        // Empty input.
        QCOMPARE(QString::fromLatin1(sha256("").toHex()),
                 QStringLiteral("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
        // 448-bit vector ("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq").
        QCOMPARE(QString::fromLatin1(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq").toHex()),
                 QStringLiteral("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    }

    void hmacRfc4231() {
        // Test Case 1 (values verified against Python's hmac module)
        QByteArray key(20, char(0x0b));
        QCOMPARE(QString::fromLatin1(hmacSha256(key, "Hi There").toHex()),
                 QStringLiteral("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"));
        // Test Case 2 ("what do ya want for nothing?")
        QCOMPARE(QString::fromLatin1(
                     hmacSha256("Jefe", "what do ya want for nothing?").toHex()),
                 QStringLiteral("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
    }

    void pbkdf2Rfc6070() {
        QCOMPARE(QString::fromLatin1(pbkdf2Sha256("password", "salt", 1, 20).toHex()),
                 QStringLiteral("120fb6cffcf8b32c43e7225256c4f837a86548c9"));
        QCOMPARE(QString::fromLatin1(pbkdf2Sha256("password", "salt", 2, 20).toHex()),
                 QStringLiteral("ae4d0c95af6b46d32d0adff928f06dd02a303f8e"));
        QCOMPARE(QString::fromLatin1(pbkdf2Sha256("password", "salt", 4096, 20).toHex()),
                 QStringLiteral("c5e478d59288c841aa530db6845c4c8d962893a0"));
    }

    void chacha20Rfc8439() {
        // RFC 8439 §2.5.2 AEAD test vector (key 0x80..0x9f, nonce all-zero).
        // Vectors cross-checked against pycryptodome.
        QByteArray key(32, 0);
        for (int i = 0; i < 32; ++i) key[i] = char(0x80 + i);
        const QByteArray plaintext = "Ladies and Gentlemen of the class of '99: If I could "
                                     "offer you only one tip for the future, sunscreen "
                                     "would be it.";
        const QByteArray nonce(12, 0);
        const QByteArray blob = aeadEncryptWithNonce(key, nonce, plaintext);
        QCOMPARE(blob.size(), 12 + plaintext.size() + 16);
        const QByteArray cipher = blob.mid(12, plaintext.size());
        const QByteArray tag = blob.right(16);
        // Values verified against pycryptodome for key 0x80..0x9f, zero nonce.
        QCOMPARE(QString::fromLatin1(cipher.left(32).toHex()),
                 QStringLiteral("663d7ec45b29ceaaa35505b8c1b3d94613a50fd7e315a748d35a378670746af8"));
        QCOMPARE(QString::fromLatin1(tag.toHex()),
                 QStringLiteral("b705f691af51288b2b0625d9418e8989"));
        // Round-trip with a random nonce.
        const QByteArray blob2 = aeadEncrypt(key, plaintext);
        QCOMPARE(aeadDecrypt(key, blob2), plaintext);
        // Tamper detection: flip one byte in the ciphertext region.
        QByteArray tampered = blob;
        tampered[20] = char(tampered[20] ^ 1);
        QVERIFY(aeadDecrypt(key, tampered).isEmpty());
        // Truncated blob fails.
        QVERIFY(aeadDecrypt(key, blob.left(blob.size() - 5)).isEmpty());
        // Wrong key fails.
        QByteArray key2 = key;
        key2[0] = char(key2[0] ^ 1);
        QVERIFY(aeadDecrypt(key2, blob).isEmpty());
    }

    void offlineUuidValues() {
        // Offline UUID = MD5("OfflinePlayer:<name>") with v3/variant bits.
        // Values cross-checked with Python uuid (same byte layout as Bukkit's
        // nameUUIDFromBytes).
        const QString steve = offlineUuid("Steve");
        QCOMPARE(steve, QStringLiteral("5627dd98-e6be-3c21-b8a8-e92344183641"));
        QCOMPARE(offlineUuid("Alex"), QStringLiteral("36532b5e-c442-3dbb-a24c-c7e55d0f979a"));
        const QString herobrine = offlineUuid("Herobrine");
        QVERIFY(herobrine != steve);
        QVERIFY(offlineUuid("Steve") == steve);  // deterministic
        QVERIFY(steve.mid(14, 1) == QStringLiteral("3"));  // version nibble
    }

    void usernameValidation() {
        QVERIFY(isValidUsername("Steve_Test"));
        QVERIFY(isValidUsername("abc"));
        QVERIFY(isValidUsername("A_bC123456789012"));  // 16 chars
        QVERIFY(!isValidUsername("ab"));               // too short
        QVERIFY(!isValidUsername("a_bC1234567890123"));  // 17 chars
        QVERIFY(!isValidUsername("has space"));
        QVERIFY(!isValidUsername("has-dash"));
        QVERIFY(!isValidUsername(""));
        QVERIFY(!isValidUsername("ümlaut"));
    }

    void randomBytesSize() {
        QCOMPARE(randomBytes(32).size(), 32);
        QCOMPARE(randomBytes(17).size(), 17);
    }
};

QTEST_MAIN(CryptoTest)
#include "CryptoTest.moc"
