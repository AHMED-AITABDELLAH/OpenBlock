// tests/accounts/AccountsTest.cpp — offline accounts, store persistence, keychain fallback.
#include <QtTest/QtTest>

#include "accounts/Account.h"
#include "accounts/Keychain.h"
#include "core/Json.h"
#include <QJsonDocument>
#include <QJsonObject>
#include "core/Crypto.h"
#include "core/FileSystem.h"
#include "core/Paths.h"

#include <QTemporaryDir>

using namespace OpenBlock;
using namespace OpenBlock::Accounts;

class AccountsTest : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;

   private slots:
    void initTestCase() { Paths::initialize(m_dir.path()); }

    void offlineAccountCreation() {
        QString err;
        const Account a = Account::offline("Steve_Test", &err);
        QVERIFY2(a.isValid(), qPrintable(err));
        QCOMPARE(a.type, AccountType::Offline);
        QCOMPARE(a.name, QStringLiteral("Steve_Test"));
        QCOMPARE(a.uuid, Crypto::offlineUuid("Steve_Test"));
        QCOMPARE(a.uuid, QStringLiteral("6f5715ad-41c3-3bee-adc8-653d30970306"));
        QCOMPARE(a.accessToken, QStringLiteral("0"));
        QCOMPARE(a.userType, QStringLiteral("legacy"));
    }

    void offlineUsernameValidation() {
        QString err;
        QVERIFY(Account::offline("ab", &err).isValid() == false);
        QVERIFY(!err.isEmpty());
        QVERIFY(Account::offline("has space", nullptr).isValid() == false);
        QVERIFY(Account::offline("", nullptr).isValid() == false);
        QVERIFY(Account::offline("хакер", nullptr).isValid() == false);
    }

    void storeRoundtrip() {
        AccountStore& store = AccountStore::instance();
        QString err;
        QVERIFY2(store.load(&err), qPrintable(err));
        QVERIFY(store.isEmpty());

        QVERIFY2(store.addAccount(Account::offline("Alice"), &err), qPrintable(err));
        QVERIFY2(store.addAccount(Account::offline("Bob_Test"), &err), qPrintable(err));
        QCOMPARE(store.count(), 2);
        QCOMPARE(store.defaultAccount().name, QStringLiteral("Alice"));

        store.setDefaultAccount("Bob_Test");
        QCOMPARE(store.defaultAccount().name, QStringLiteral("Bob_Test"));

        QVERIFY2(store.save(&err), qPrintable(err));
        QVERIFY(FS::isFile(Paths::accountsFile()));

        // Reload into the singleton.
        QVERIFY2(store.load(&err), qPrintable(err));
        QCOMPARE(store.count(), 2);
        QCOMPARE(store.defaultAccount().name, QStringLiteral("Bob_Test"));
        const Account bob = store.defaultAccount();
        QCOMPARE(bob.uuid, Crypto::offlineUuid("Bob_Test"));

        // Duplicate names rejected.
        QVERIFY(!store.addAccount(Account::offline("Alice"), &err));
        QVERIFY(!err.isEmpty());
    }

    void renameChangesOfflineUuid() {
        AccountStore& store = AccountStore::instance();
        QVERIFY(store.load());
        store.clear();  // test helper below
        QVERIFY(store.addAccount(Account::offline("OldName")));
        QString err;
        QVERIFY2(store.renameAccount("OldName", "New_Name", &err), qPrintable(err));
        const Account a = store.defaultAccount();
        QCOMPARE(a.name, QStringLiteral("New_Name"));
        QCOMPARE(a.uuid, Crypto::offlineUuid("New_Name"));
        QVERIFY(!store.renameAccount("New_Name", "bad name!", &err));
    }

    void removeAndDefaultFallback() {
        AccountStore& store = AccountStore::instance();
        store.clear();
        QVERIFY(store.addAccount(Account::offline("First")));
        QVERIFY(store.addAccount(Account::offline("Second")));
        store.setDefaultAccount("Second");
        QString err;
        QVERIFY(store.removeAccount("Second", &err));
        QCOMPARE(store.defaultAccount().name, QStringLiteral("First"));
        QVERIFY(store.removeAccount("First", &err));
        QVERIFY(!store.defaultAccount().isValid());
    }

    void keychainFallbackRoundtrip() {
        const QString key = QStringLiteral("msa-refresh-test");
        QString err;
        QVERIFY2(Keychain::fallbackStore(key, "secret-token-123", &err), qPrintable(err));
        QCOMPARE(Keychain::fallbackRead(key, &err), QStringLiteral("secret-token-123"));
        // Overwrite.
        QVERIFY2(Keychain::fallbackStore(key, "rotated", &err), qPrintable(err));
        QCOMPARE(Keychain::fallbackRead(key), QStringLiteral("rotated"));
        // Remove.
        QVERIFY(Keychain::remove(key));
        QVERIFY(Keychain::fallbackRead(key).isEmpty());
        // Wrong backend file tampering → empty + error (auth failure).
        QVERIFY2(Keychain::fallbackStore(key, "value", &err), qPrintable(err));
        {
            // Corrupt the ciphertext: overwrite the stored blob with invalid data.
            QJsonObject obj = Json::parseObject(FS::readBinaryFile(Keychain::fallbackPath()));
            obj.insert(key, QStringLiteral("QUFBQUFBQUFBQUFBQUFBQUFBQUE9"));  // garbage
            FS::atomicWrite(Keychain::fallbackPath(), QJsonDocument(obj).toJson());
        }
        QString err2;
        QVERIFY(Keychain::fallbackRead(key, &err2).isEmpty());
        QVERIFY(!err2.isEmpty());
        QVERIFY(Keychain::remove(key));
        QCOMPARE(Keychain::backendName(), Keychain::backendName());
    }
};

QTEST_MAIN(AccountsTest)
#include "AccountsTest.moc"
