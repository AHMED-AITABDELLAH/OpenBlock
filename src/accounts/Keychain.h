// accounts/Keychain.h — secure credential storage: OS keychain where available,
// encrypted-file fallback (ChaCha20-Poly1305, PBKDF2-HMAC-SHA256 key derivation).
#pragma once

#include <QString>

namespace OpenBlock::Accounts {

/// Secrets (Microsoft refresh tokens) are stored under a logical key.
/// Priority: Windows Credential Manager (via DPAPI-protected file in this build),
/// macOS Keychain (`security` CLI), Linux Secret Service (`secret-tool`) when
/// available, then the encrypted-file fallback — always functional, machine-bound.
class Keychain {
   public:
    /// Store a secret under `key`. Returns false on failure.
    static bool store(const QString& key, const QString& secret, QString* error = nullptr);
    /// Read a secret (empty when missing).
    static QString read(const QString& key, QString* error = nullptr);
    /// Delete a secret.
    static bool remove(const QString& key);

    /// Name of the backend in use ("keychain-macos", "secret-tool", "encrypted-file").
    static QString backendName();

    /// Encrypted-file fallback primitives (exposed for tests).
    static QString fallbackPath();
    static bool fallbackStore(const QString& key, const QString& secret, QString* error = nullptr);
    static QString fallbackRead(const QString& key, QString* error = nullptr);
};

}  // namespace OpenBlock::Accounts
