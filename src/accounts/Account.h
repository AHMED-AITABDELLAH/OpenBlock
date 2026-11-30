// accounts/Account.h — offline and Microsoft accounts, auth session for launch.
#pragma once

#include <QDateTime>
#include <QString>

namespace OpenBlock::Accounts {

enum class AccountType { Offline, Microsoft };

/// An account profile. Offline accounts need only a name; the UUID is the standard
/// offline UUID v3 of "OfflinePlayer:<name>". Microsoft accounts carry tokens
/// (secrets stored via the OS keychain / encrypted fallback, not in this struct on
/// disk — this struct holds session-cached access tokens only).
struct Account {
    AccountType type = AccountType::Offline;
    QString name;         // profile name shown + used as --username
    QString uuid;         // Mojang profile UUID (offline-derived for offline accounts)
    QString accessToken;  // session token ("0" for offline)
    QString userType;     // "legacy" (offline) / "msa" (Microsoft)
    // Microsoft extras:
    QString refreshToken;
    QDateTime accessTokenExpiry;

    bool isValid() const;
    /// Offline account factory: validates the username, derives the offline UUID.
    static Account offline(const QString& username, QString* error = nullptr);
};

/// Everything the launch pipeline needs from an account.
struct AuthSession {
    QString username;
    QString uuid;
    QString accessToken;
    QString userType;
    bool valid = false;
};

/// Validate a Minecraft username: 3-16 chars, [A-Za-z0-9_].
bool isValidUsername(const QString& username);

/// Account persistence: accounts.json + default account + rename/delete.
/// Secrets (Microsoft refresh tokens) go through the Keychain; the JSON keeps
/// only non-secret fields.
class AccountStore {
   public:
    static AccountStore& instance();

    bool load(QString* error = nullptr);
    bool save(QString* error = nullptr);

    QList<Account> accounts() const;
    Account defaultAccount() const;  // invalid account when none
    void setDefaultAccount(const QString& name);
    bool addAccount(const Account& account, QString* error = nullptr);
    bool removeAccount(const QString& name, QString* error = nullptr);
    bool renameAccount(const QString& oldName, const QString& newName, QString* error = nullptr);
    void updateAccount(const Account& account);  // replace by name
    bool hasOfflineAccountNamed(const QString& name) const;
    int count() const { return int(m_accounts.size()); }
    bool isEmpty() const { return m_accounts.isEmpty(); }
    /// Test/migration helper: wipe in-memory state (does not touch disk).
    void clear() {
        m_accounts.clear();
        m_defaultName.clear();
    }

   private:
    AccountStore() = default;
    QList<Account> m_accounts;
    QString m_defaultName;
};

}  // namespace OpenBlock::Accounts
