// accounts/Account.cpp
#include "Account.h"

#include "../core/Crypto.h"
#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Paths.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QMutexLocker>

namespace OpenBlock::Accounts {

bool isValidUsername(const QString& username) { return Crypto::isValidUsername(username); }

bool Account::isValid() const {
    if (type == AccountType::Offline) {
        return isValidUsername(name) && !uuid.isEmpty() && uuid == Crypto::offlineUuid(name);
    }
    return !name.isEmpty() && !uuid.isEmpty();
}

Account Account::offline(const QString& username, QString* error) {
    if (!isValidUsername(username)) {
        if (error)
            *error = QStringLiteral("Invalid username: 3-16 characters, letters, digits, "
                                    "underscore only");
        return {};
    }
    Account a;
    a.type = AccountType::Offline;
    a.name = username;
    a.uuid = Crypto::offlineUuid(username);
    a.accessToken = QStringLiteral("0");  // vanilla accepts 0/dummy for offline
    a.userType = QStringLiteral("legacy");
    return a;
}

// ------------------------------------------------------------ AccountStore --
namespace {
QMutex g_storeMutex;

Account accountFromJson(const QJsonObject& o) {
    Account a;
    const QString t = Json::getString(o, "type");
    a.type = (t == QStringLiteral("msa")) ? AccountType::Microsoft : AccountType::Offline;
    a.name = Json::getString(o, "name");
    a.uuid = Json::getString(o, "uuid");
    a.accessToken = Json::getString(o, "accessToken");
    a.userType = Json::getString(o, "userType");
    a.refreshToken = Json::getString(o, "refreshToken");
    const qint64 exp = Json::getInt64(o, "accessTokenExpiry");
    if (exp > 0) a.accessTokenExpiry = QDateTime::fromSecsSinceEpoch(exp);
    return a;
}

QJsonObject accountToJson(const Account& a) {
    QJsonObject o;
    o.insert(u"type", a.type == AccountType::Microsoft ? QStringLiteral("msa")
                                                       : QStringLiteral("offline"));
    o.insert(u"name", a.name);
    o.insert(u"uuid", a.uuid);
    o.insert(u"accessToken", a.accessToken);
    o.insert(u"userType", a.userType);
    if (!a.refreshToken.isEmpty()) o.insert(u"refreshToken", a.refreshToken);
    if (a.accessTokenExpiry.isValid())
        o.insert(u"accessTokenExpiry", a.accessTokenExpiry.toSecsSinceEpoch());
    return o;
}
}  // namespace

AccountStore& AccountStore::instance() {
    static AccountStore store;
    return store;
}

bool AccountStore::load(QString* error) {
    QMutexLocker lock(&g_storeMutex);
    m_accounts.clear();
    m_defaultName.clear();
    const QByteArray bytes = FS::readBinaryFile(Paths::accountsFile());
    if (bytes.isEmpty()) return true;  // fresh install
    const QJsonObject root = Json::parseObject(bytes, error);
    if (root.isEmpty()) {
        // Corrupt store: back up, start clean.
        FS::atomicCopy(Paths::accountsFile(), Paths::accountsFile() + QStringLiteral(".corrupt"),
                       nullptr);
        return false;
    }
    m_defaultName = Json::getString(root, "defaultAccount");
    for (const QJsonValue& v : Json::getArray(root, "accounts")) {
        const Account a = accountFromJson(v.toObject());
        if (a.isValid() || a.type == AccountType::Microsoft) m_accounts.push_back(a);
    }
    return true;
}

bool AccountStore::save(QString* error) {
    QMutexLocker lock(&g_storeMutex);
    QJsonObject root;
    root.insert(u"defaultAccount", m_defaultName);
    QJsonArray arr;
    for (const Account& a : m_accounts) arr.append(accountToJson(a));
    root.insert(u"accounts", arr);
    QJsonDocument doc(root);
    return FS::atomicWrite(Paths::accountsFile(),
                           doc.toJson(QJsonDocument::Indented), error);
}

QList<Account> AccountStore::accounts() const {
    QMutexLocker lock(&g_storeMutex);
    return m_accounts;
}

Account AccountStore::defaultAccount() const {
    QMutexLocker lock(&g_storeMutex);
    for (const Account& a : m_accounts)
        if (a.name == m_defaultName) return a;
    // fall back to the first account
    if (!m_accounts.isEmpty()) return m_accounts.first();
    return {};
}

void AccountStore::setDefaultAccount(const QString& name) {
    QMutexLocker lock(&g_storeMutex);
    m_defaultName = name;
}

bool AccountStore::addAccount(const Account& account, QString* error) {
    QMutexLocker lock(&g_storeMutex);
    if (!account.isValid()) {
        if (error) *error = QStringLiteral("Account is not valid");
        return false;
    }
    for (const Account& a : m_accounts) {
        if (a.name == account.name) {
            if (error) *error = QStringLiteral("An account with this name already exists");
            return false;
        }
    }
    m_accounts.push_back(account);
    if (m_defaultName.isEmpty()) m_defaultName = account.name;
    return true;
}

bool AccountStore::removeAccount(const QString& name, QString* error) {
    QMutexLocker lock(&g_storeMutex);
    for (int i = 0; i < m_accounts.size(); ++i) {
        if (m_accounts[i].name == name) {
            m_accounts.removeAt(i);
            if (m_defaultName == name) {
                m_defaultName = m_accounts.isEmpty() ? QString() : m_accounts.first().name;
            }
            return true;
        }
    }
    if (error) *error = QStringLiteral("No such account");
    return false;
}

bool AccountStore::renameAccount(const QString& oldName, const QString& newName,
                                 QString* error) {
    QMutexLocker lock(&g_storeMutex);
    // Offline accounts: renaming changes the username -> the UUID must change too.
    for (Account& a : m_accounts) {
        if (a.name != oldName) continue;
        if (a.type == AccountType::Offline) {
            if (!isValidUsername(newName)) {
                if (error) *error = QStringLiteral("Invalid username");
                return false;
            }
            a.name = newName;
            a.uuid = Crypto::offlineUuid(newName);
        } else {
            a.name = newName;
        }
        if (m_defaultName == oldName) m_defaultName = newName;
        return true;
    }
    if (error) *error = QStringLiteral("No such account");
    return false;
}

void AccountStore::updateAccount(const Account& account) {
    QMutexLocker lock(&g_storeMutex);
    for (Account& a : m_accounts) {
        if (a.name == account.name && a.type == account.type) {
            a = account;
            return;
        }
    }
}

bool AccountStore::hasOfflineAccountNamed(const QString& name) const {
    QMutexLocker lock(&g_storeMutex);
    for (const Account& a : m_accounts)
        if (a.type == AccountType::Offline && a.name == name) return true;
    return false;
}

}  // namespace OpenBlock::Accounts
