// accounts/Keychain.cpp
#include "Keychain.h"

#include "../core/Crypto.h"
#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Paths.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QProcess>

namespace OpenBlock::Accounts {

namespace {

QJsonObject& fallbackIndex() {
    static QJsonObject idx;
    return idx;
}

QString fallbackPathImpl() {
    return Paths::root() + QStringLiteral("/credentials.enc.json");
}

QMutex& fallbackMutex() {
    static QMutex m;
    return m;
}

bool loadFallbackIndex() {
    const QByteArray bytes = FS::readBinaryFile(fallbackPathImpl());
    if (bytes.isEmpty()) return true;
    fallbackIndex() = Json::parseObject(bytes);
    return true;
}

bool saveFallbackIndex(QString* error) {
    return FS::atomicWrite(fallbackPathImpl(),
                           QJsonDocument(fallbackIndex()).toJson(QJsonDocument::Indented),
                           error);
}

/// Derive the file-encryption key: PBKDF2 over a machine-specific secret + app salt.
/// This binds the file to this machine/user (not a cryptographic secret replacement
/// for the OS keychain — it is the documented fallback).
QByteArray fileKey() {
    QString machineId;
#ifdef Q_OS_LINUX
    machineId = FS::readTextFile(QStringLiteral("/etc/machine-id")).trimmed();
    if (machineId.isEmpty()) machineId = FS::readTextFile(QStringLiteral("/var/lib/dbus/machine-id")).trimmed();
#elif defined(Q_OS_MACOS)
    QProcess p;
    p.start(QStringLiteral("/usr/sbin/ioreg"), {QStringLiteral("-rd1"),
                                                QStringLiteral("-c"),
                                                QStringLiteral("IOPlatformExpertDevice")});
    p.waitForFinished(3000);
    machineId = QString::fromUtf8(p.readAllStandardOutput());
#else
    machineId = qEnvironmentVariable("COMPUTERNAME") + qEnvironmentVariable("USERNAME");
#endif
    if (machineId.isEmpty()) machineId = QStringLiteral("openblock-fallback-machine");
    return Crypto::pbkdf2Sha256(machineId.toUtf8(),
                                QByteArray("OpenBlockLauncher-credential-fallback-v1"), 60000, 32);
}

}  // namespace

QString Keychain::fallbackPath() { return fallbackPathImpl(); }

bool Keychain::fallbackStore(const QString& key, const QString& secret, QString* error) {
    QMutexLocker lock(&fallbackMutex());
    loadFallbackIndex();
    const QByteArray enc =
        Crypto::aeadEncrypt(fileKey(), secret.toUtf8());
    if (enc.isEmpty()) {
        if (error) *error = QStringLiteral("Encryption failed");
        return false;
    }
    fallbackIndex().insert(key, QString::fromLatin1(enc.toBase64()));
    return saveFallbackIndex(error);
}

QString Keychain::fallbackRead(const QString& key, QString* error) {
    QMutexLocker lock(&fallbackMutex());
    loadFallbackIndex();
    const QJsonValue v = fallbackIndex().value(key);
    if (!v.isString()) return {};
    const QByteArray blob = QByteArray::fromBase64(v.toString().toLatin1());
    const QByteArray plain = Crypto::aeadDecrypt(fileKey(), blob);
    if (plain.isEmpty()) {
        if (error) *error = QStringLiteral("Credential decryption failed");
        return {};
    }
    return QString::fromUtf8(plain);
}

bool Keychain::store(const QString& key, const QString& secret, QString* error) {
#if defined(Q_OS_MACOS)
    // macOS Keychain via the `security` CLI.
    QProcess p;
    p.start(QStringLiteral("/usr/bin/security"),
            {QStringLiteral("add-generic-password"), QStringLiteral("-s"), key,
             QStringLiteral("-a"), QStringLiteral("openblock"), QStringLiteral("-w"), secret,
             QStringLiteral("-U")});
    if (p.waitForFinished(5000) && p.exitCode() == 0) return true;
    return fallbackStore(key, secret, error);
#elif defined(Q_OS_LINUX)
    // Secret Service (GNOME Keyring / KWallet) via secret-tool when present.
    QProcess p;
    p.start(QStringLiteral("secret-tool"),
            {QStringLiteral("store"), QStringLiteral("--label=openblock"), key, key});
    if (p.waitForStarted(1500)) {
        p.write(secret.toUtf8());
        p.closeWriteChannel();
        if (p.waitForFinished(5000) && p.exitCode() == 0) return true;
    }
    return fallbackStore(key, secret, error);
#else
    return fallbackStore(key, secret, error);
#endif
}

QString Keychain::read(const QString& key, QString* error) {
#if defined(Q_OS_MACOS)
    QProcess p;
    p.start(QStringLiteral("/usr/bin/security"),
            {QStringLiteral("find-generic-password"), QStringLiteral("-s"), key,
             QStringLiteral("-a"), QStringLiteral("openblock"), QStringLiteral("-w")});
    if (p.waitForFinished(5000) && p.exitCode() == 0) {
        return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    }
    return fallbackRead(key, error);
#elif defined(Q_OS_LINUX)
    QProcess p;
    p.start(QStringLiteral("secret-tool"), {QStringLiteral("lookup"), key, key});
    if (p.waitForStarted(1500) && p.waitForFinished(5000) && p.exitCode() == 0) {
        const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
        if (!out.isEmpty()) return out;
    }
    return fallbackRead(key, error);
#else
    return fallbackRead(key, error);
#endif
}

bool Keychain::remove(const QString& key) {
#if defined(Q_OS_MACOS)
    QProcess p;
    p.start(QStringLiteral("/usr/bin/security"),
            {QStringLiteral("delete-generic-password"), QStringLiteral("-s"), key,
             QStringLiteral("-a"), QStringLiteral("openblock")});
    p.waitForFinished(5000);
#endif
    QMutexLocker lock(&fallbackMutex());
    loadFallbackIndex();
    if (fallbackIndex().contains(key)) {
        fallbackIndex().remove(key);
        return saveFallbackIndex(nullptr);
    }
    return true;
}

QString Keychain::backendName() {
#if defined(Q_OS_MACOS)
    return QStringLiteral("keychain-macos");
#elif defined(Q_OS_LINUX)
    QProcess p;
    p.start(QStringLiteral("which"), {QStringLiteral("secret-tool")});
    p.waitForFinished(1500);
    if (p.exitCode() == 0) return QStringLiteral("secret-tool");
    return QStringLiteral("encrypted-file");
#else
    return QStringLiteral("encrypted-file");
#endif
}

}  // namespace OpenBlock::Accounts
