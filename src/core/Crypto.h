// core/Crypto.h — self-contained crypto for the credential-store fallback + offline UUIDs.
//
// Contents:
//  * SHA-256 + HMAC-SHA256 + PBKDF2-HMAC-SHA256 (RFC 6234 / 4231 / 6070)
//  * ChaCha20 + Poly1305 AEAD (RFC 8439) used to encrypt the credential file
//  * Offline Minecraft UUID (UUID v3 of "OfflinePlayer:<name>", Bukkit-compatible)
//
// These are tested against the RFC vectors in tests/core/CryptoTest.cpp.
#pragma once

#include <QByteArray>
#include <QString>

namespace OpenBlock::Crypto {

// ---- SHA-256 ---------------------------------------------------------------
QByteArray sha256(const QByteArray& data);
QByteArray hmacSha256(const QByteArray& key, const QByteArray& data);
/// RFC 2898 PBKDF2 with HMAC-SHA256.
QByteArray pbkdf2Sha256(const QByteArray& password, const QByteArray& salt, int iterations,
                        int dkLen);

// ---- ChaCha20-Poly1305 (RFC 8439) ------------------------------------------
/// Encrypt: returns nonce||ciphertext||tag. `key` must be 32 bytes.
QByteArray aeadEncrypt(const QByteArray& key32, const QByteArray& plaintext);
/// Encrypt with an explicit 12-byte nonce (deterministic; used by tests and
/// callers that already have a nonce). Returns nonce||ciphertext||tag.
QByteArray aeadEncryptWithNonce(const QByteArray& key32, const QByteArray& nonce12,
                                const QByteArray& plaintext);
/// Decrypt aeadEncrypt output; returns empty on any failure (auth or format).
QByteArray aeadDecrypt(const QByteArray& key32, const QByteArray& blob);

// ---- Offline identity ------------------------------------------------------
/// Offline UUID v3 (MD5) of "OfflinePlayer:<username>" — same layout as the
/// vanilla/Bukkit offline-mode UUID. Returns canonical dashed lowercase form.
QString offlineUuid(const QString& username);
/// Username validation: 3-16 chars, [A-Za-z0-9_].
bool isValidUsername(const QString& username);

/// 32 random bytes (Qt::Crypto-quality where available).
QByteArray randomBytes(int count);

}  // namespace OpenBlock::Crypto
