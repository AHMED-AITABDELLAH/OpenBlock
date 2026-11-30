// java/Java.cpp
#include "Java.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../core/Logging.h"
#include "../core/Paths.h"
#include "../net/Net.h"

#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QSysInfo>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace OpenBlock::Java {

// ------------------------------------------------------------ JavaChecker ---
JavaChecker::Result JavaChecker::check(const QString& javaPath, int timeoutMs) {
    Result result;
    QFileInfo fi(javaPath);
    if (!fi.exists()) {
        result.errorText = QStringLiteral("Java executable not found: %1").arg(javaPath);
        return result;
    }
    QProcess proc;
    proc.start(javaPath, {QStringLiteral("-XshowSettings:properties"), QStringLiteral("-version")});
    if (!proc.waitForStarted(5000)) {
        result.errorText = QStringLiteral("Cannot start %1").arg(javaPath);
        return result;
    }
    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        result.errorText = QStringLiteral("Java check timed out");
        return result;
    }
    const QString output =
        QString::fromUtf8(proc.readAllStandardError() + proc.readAllStandardOutput());

    // Version line: openjdk version "17.0.10" / java version "1.8.0_392"
    static const QRegularExpression versionRe(
        QStringLiteral(R"re(version "((\d+)(?:\.(\d+))?[._]?(\d*)[^"]*)")re"));
    const QRegularExpressionMatch m = versionRe.match(output);
    if (!m.hasMatch()) {
        result.errorText = QStringLiteral("Could not parse java version output");
        return result;
    }
    JavaInstall& inst = result.install;
    inst.version = m.captured(1);
    const int first = m.captured(2).toInt();
    if (first == 1) {
        inst.major = m.captured(3).toInt();  // legacy "1.8.0" -> 8
    } else {
        inst.major = first;
    }
    // Architecture: os.arch property line.
    static const QRegularExpression archRe(QStringLiteral("os\\.arch = (\\S+)"));
    const QRegularExpressionMatch am = archRe.match(output);
    const QString osArch = am.hasMatch() ? am.captured(1) : QStringLiteral("unknown");
    inst.is64Bit = !osArch.contains(QStringLiteral("x86")) || osArch == QStringLiteral("x64");
    if (osArch == QStringLiteral("x86")) inst.is64Bit = false;
    // Vendor hints.
    if (output.contains(QStringLiteral("Temurin"))) inst.vendor = QStringLiteral("Eclipse Temurin");
    else if (output.contains(QStringLiteral("GraalVM"))) inst.vendor = QStringLiteral("GraalVM");
    else if (output.contains(QStringLiteral("Oracle"))) inst.vendor = QStringLiteral("Oracle");
    else inst.vendor = QStringLiteral("OpenJDK");
    // Real path (resolve symlinks like /usr/bin/java -> /etc/alternatives/...).
    inst.path = QFileInfo(javaPath).canonicalFilePath();
    if (inst.path.isEmpty()) inst.path = javaPath;
    inst.homeDir = QFileInfo(inst.path).dir().absolutePath();
    result.ok = inst.isValid();
    return result;
}

// ---------------------------------------------------------- JavaDiscovery ---
QList<JavaInstall> JavaDiscovery::scanAll() {
    QList<JavaInstall> all;
    all << scanEnvironment();
    all << scanCommonPaths();
    all << scanAdoptiumDirs();
    all << scanSdkman();
    all << scanHomebrew();
#ifdef Q_OS_WIN
    all << scanWindowsRegistry();
#endif
    QList<JavaInstall> checked;
    for (const JavaInstall& candidate : all) {
        const JavaChecker::Result r = JavaChecker::check(candidate.path);
        if (r.ok) checked.push_back(r.install);
    }
    return dedupe(checked);
}

QList<JavaInstall> JavaDiscovery::scanEnvironment() {
    QList<JavaInstall> out;
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    // JAVA_HOME
    const QString javaHome = env.value(QStringLiteral("JAVA_HOME"));
    if (!javaHome.isEmpty()) {
        out.push_back({javaHome + QStringLiteral("/bin/java")});
    }
#ifdef Q_OS_WIN
    if (!javaHome.isEmpty()) out.push_back({javaHome + QStringLiteral("\\bin\\java.exe")});
#endif
    // PATH entries with a java binary
    const QString path = env.value(QStringLiteral("PATH"));
    for (const QString& dir : path.split(QDir::listSeparator(), Qt::SkipEmptyParts)) {
        QString candidate = dir + QStringLiteral("/java");
#ifdef Q_OS_WIN
        candidate = dir + QStringLiteral("\\java.exe");
#endif
        if (QFileInfo::exists(candidate)) out.push_back({candidate});
    }
    return out;
}

QList<JavaInstall> JavaDiscovery::scanCommonPaths() {
    QList<JavaInstall> out;
    QStringList dirs;
#ifdef Q_OS_WIN
    const QStringList programFiles = {
        qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("ProgramFiles(x86)"),
        qEnvironmentVariable("ProgramW6432")};
    for (const QString& pf : programFiles) {
        if (pf.isEmpty()) continue;
        dirs << pf + QStringLiteral("\\Java\\jre*") << pf + QStringLiteral("\\Java\\jdk*")
             << pf + QStringLiteral("\\Eclipse Adoptium\\jre-*")
             << pf + QStringLiteral("\\Eclipse Adoptium\\jdk-*")
             << pf + QStringLiteral("\\AdoptOpenJDK\\*")
             << pf + QStringLiteral("\\Zulu\\*");
    }
#elif defined(Q_OS_MACOS)
    dirs << QStringLiteral("/Library/Java/JavaVirtualMachines/*.jdk/Contents/Home/bin/java")
         << QStringLiteral("/System/Library/Java/JavaVirtualMachines/*.jdk/Contents/Home/bin/java")
         << QStringLiteral("/opt/homebrew/opt/openjdk*/bin/java");
#else
    dirs << QStringLiteral("/usr/lib/jvm/*/bin/java") << QStringLiteral("/opt/java/*/bin/java")
         << QStringLiteral("/opt/jdk*/bin/java") << QStringLiteral("/usr/java/*/bin/java");
#endif
    for (const QString& pattern : dirs) {
        const QFileInfo fi(pattern);
        // QFileInfo on wildcards: use QDir matching instead.
        const int wildcard = pattern.indexOf(u'*');
        if (wildcard < 0) {
            if (QFileInfo::exists(pattern)) out.push_back({pattern});
            continue;
        }
        const QString dirPath = pattern.left(pattern.lastIndexOf(u'/'));
        const QString namePattern = pattern.mid(pattern.lastIndexOf(u'/') + 1);
        QDir d(dirPath);
        const QString nameBase = namePattern.left(namePattern.indexOf(u'*'));
        for (const QString& entry :
             d.entryList({nameBase + u'*'}, QDir::Dirs | QDir::NoDotAndDotDot)) {
            QString candidate = dirPath + u'/' + entry;
            // Expand the rest of the pattern after the star.
            const QString rest = namePattern.mid(namePattern.indexOf(u'*') + 1);
            candidate += u'/' + rest;
            if (QFileInfo::exists(candidate)) out.push_back({candidate});
        }
    }
    return out;
}

QList<JavaInstall> JavaDiscovery::scanWindowsRegistry() {
    QList<JavaInstall> out;
#ifdef Q_OS_WIN
    // JavaSoft keys: HKLM\SOFTWARE\JavaSoft\Java Runtime Environment\<version>\JavaHome
    const QStringList roots = {
        QStringLiteral(R"(HKEY_LOCAL_MACHINE\SOFTWARE\JavaSoft\Java Runtime Environment)"),
        QStringLiteral(R"(HKEY_LOCAL_MACHINE\SOFTWARE\JavaSoft\JDK)"),
        QStringLiteral(R"(HKEY_LOCAL_MACHINE\SOFTWARE\Eclipse Adoptium\JDK)"),
        QStringLiteral(R"(HKEY_LOCAL_MACHINE\SOFTWARE\Eclipse Adoptium\JRE)")};
    for (const QString& root : roots) {
        QSettings settings(root, QSettings::NativeFormat);
        const QStringList groups = settings.childGroups();
        for (const QString& g : groups) {
            settings.beginGroup(g);
            const QString javaHome = settings.value(QStringLiteral("JavaHome")).toString();
            settings.endGroup();
            if (!javaHome.isEmpty()) {
                out.push_back({javaHome + QStringLiteral("\\bin\\java.exe")});
            }
        }
    }
#endif
    return out;
}

QList<JavaInstall> JavaDiscovery::scanSdkman() {
    QList<JavaInstall> out;
    const QString base = QDir::homePath() + QStringLiteral("/.sdkman/candidates/java");
    QDir dir(base);
    if (!dir.exists()) return out;
    for (const QString& entry : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        out.push_back({base + u'/' + entry + QStringLiteral("/bin/java")});
    }
    return out;
}

QList<JavaInstall> JavaDiscovery::scanHomebrew() {
    QList<JavaInstall> out;
#ifdef Q_OS_MACOS
    const QStringList prefixes = {QStringLiteral("/opt/homebrew"), QStringLiteral("/usr/local")};
    for (const QString& p : prefixes) {
        QDir d(p + QStringLiteral("/opt"));
        for (const QString& entry : d.entryList({QStringLiteral("openjdk*")},
                                                QDir::Dirs | QDir::NoDotAndDotDot)) {
            out.push_back({p + QStringLiteral("/opt/") + entry + QStringLiteral("/bin/java")});
        }
    }
#endif
    return out;
}

QList<JavaInstall> JavaDiscovery::scanAdoptiumDirs() {
    QList<JavaInstall> out;
    QStringList dirs = {QDir::homePath() + QStringLiteral("/.jdks"),
                        QStringLiteral("/usr/lib/jvm")};
    for (const QString& d : dirs) {
        QDir dir(d);
        if (!dir.exists()) continue;
        for (const QString& entry : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            out.push_back({d + u'/' + entry + QStringLiteral("/bin/java")});
        }
    }
    return out;
}

QList<JavaInstall> JavaDiscovery::dedupe(const QList<JavaInstall>& installs) {
    QList<JavaInstall> out;
    for (const JavaInstall& inst : installs) {
        bool dup = false;
        for (int i = 0; i < out.size(); ++i) {
            if (QFileInfo(out[i].path).canonicalFilePath() ==
                QFileInfo(inst.path).canonicalFilePath()) {
                dup = true;
                if (inst.major > out[i].major) out[i] = inst;
                break;
            }
        }
        if (!dup) out.push_back(inst);
    }
    return out;
}

// -------------------------------------------------------------- JavaCompat ---
int JavaCompat::requiredMajor(const QString& mcVersion) {
    // Parse "1.X.Y(-rcN/-preN/...)".
    static const QRegularExpression re(QStringLiteral("^1\\.(\\d+)(?:\\.(\\d+))?"));
    const QRegularExpressionMatch m = re.match(mcVersion);
    if (!m.hasMatch()) return 8;  // unknown/old (alpha/beta/classic) -> 8 is safest
    const int minor = m.captured(1).toInt();
    const int patch = m.captured(2).isEmpty() ? 0 : m.captured(2).toInt();
    if (minor >= 21) return 21;                // 1.21+
    if (minor == 20 && patch >= 5) return 21;  // 1.20.5+
    if (minor >= 18) return 17;                // 1.18-1.20.4
    if (minor == 17) return 16;                // 1.17.x needs 16 (17 also works)
    if (minor == 16) return 8;                 // 1.16.x works on 8
    if (minor >= 9) return 8;                  // 1.9 - 1.16.5: Java 8
    return 8;                                  // 1.x and legacy: Java 8
}

JavaCompat::Verdict JavaCompat::verdict(const JavaInstall& install, int requiredMajor) {
    if (!install.isValid()) return Verdict::Unknown;
    if (install.major < requiredMajor) return Verdict::TooOld;
    if (install.major > requiredMajor + 12) return Verdict::TooNew;  // far future JVMs
    return Verdict::Ok;
}

QString JavaCompat::verdictMessage(Verdict v, const JavaInstall& install, int requiredMajor) {
    switch (v) {
        case Verdict::Ok:
            return QStringLiteral("Java %1 is compatible (required: %2+)")
                .arg(install.major)
                .arg(requiredMajor);
        case Verdict::TooOld:
            return QStringLiteral("Java %1 is too old: Minecraft needs Java %2+")
                .arg(install.major)
                .arg(requiredMajor);
        case Verdict::TooNew:
            return QStringLiteral("Java %1 may be incompatible with this version (expected %2)")
                .arg(install.major)
                .arg(requiredMajor);
        case Verdict::BitnessMismatch:
            return QStringLiteral("32-bit Java detected — modern Minecraft needs 64-bit");
        case Verdict::Unknown:
            return QStringLiteral("Java installation could not be checked");
    }
    return {};
}

qint64 JavaCompat::suggestedMemoryMiB(qint64 systemRamBytes) {
    const qint64 totalMiB = systemRamBytes / (1024 * 1024);
    const qint64 suggestion = qBound<qint64>(qint64(1024), totalMiB / 8, qint64(8192));
    return suggestion;
}

// ---------------------------------------------------------- RuntimeManager ---
QString RuntimeManager::adoptiumUrl(int major, const QString& osName, const QString& arch) {
    // Adoptium API v3: latest release JRE for the major version.
    return QStringLiteral("https://api.adoptium.net/v3/binary/latest/%1/ga/%2/%3/jre/hotspot/"
                          "normal/eclipse")
        .arg(major)
        .arg(osName, arch);
}

RuntimeManager::RuntimeInfo RuntimeManager::runtimeInfo(int major) {
    RuntimeInfo info;
    info.major = major;
    const QString base = Paths::runtimeDir(major);
    if (!FS::isDirectory(base)) return info;
    // Find the java executable (layout differs per OS: bin/java or bin/java.exe).
    QString javaPath = base + QStringLiteral("/bin/java");
#ifdef Q_OS_WIN
    javaPath = base + QStringLiteral("/bin/java.exe");
#endif
    // Adoptium archives extract a top-level folder like "jdk-17.0.10+7-jre" — search.
    if (!FS::isFile(javaPath)) {
        const auto entries = FS::listDirectory(base, {}, true, false);
        for (const auto& e : entries) {
            const QString candidate = e.path + QStringLiteral("/bin/java");
#ifdef Q_OS_WIN
            candidate = e.path + QStringLiteral("/bin/java.exe");
#endif
            if (FS::isFile(candidate)) {
                javaPath = candidate;
                break;
            }
        }
    }
    info.installed = FS::isFile(javaPath);
    info.javaPath = javaPath;
    return info;
}

TaskPtr RuntimeManager::installTask(int major, const QString& osName, const QString& arch) {
    const QString url = adoptiumUrl(major, osName, arch);
    const QString base = Paths::runtimeDir(major);
    const QString archivePath =
        Paths::tmpDir() + QStringLiteral("/jre-%1.%2")
            .arg(major)
            .arg(osName == QStringLiteral("windows") ? QStringLiteral("zip")
                                                     : QStringLiteral("tar.gz"));

    // Composite task: download -> verify (magic) -> extract -> marker.
    class InstallTask : public Task {
       public:
        InstallTask(QString url, QString archivePath, QString base, int major)
            : m_url(std::move(url)), m_archive(std::move(archivePath)), m_base(std::move(base)),
              m_major(major) {}
        void start() override {
            m_state = TaskState::Running;
            Q_EMIT started();
            Net::RequestSpec spec;
            spec.url = QUrl(m_url);
            spec.destPath = m_archive;
            spec.cacheMode = Net::CacheMode::NoCache;
            spec.maxRetries = 2;
            spec.timeoutMs = 120000;
            // The binary redirect endpoint doesn't provide a hash; rely on gzip/zip
            // magic + successful extraction, then a Java check by the caller.
            m_request = std::make_shared<Net::NetRequest>(spec);
            connect(m_request.get(), &Task::finished, this, [this](bool ok, const QString& err) {
                if (!ok) {
                    fail(QStringLiteral("JRE download failed: %1").arg(err));
                    return;
                }
                extract();
            });
            m_request->start();
        }
        void abort() override {
            Task::abort();
            if (m_request) m_request->abort();
        }
       private:
        void extract() {
            if (isAborted()) {
                fail(QStringLiteral("Aborted"));
                return;
            }
            setStatusText(QStringLiteral("Extracting JRE %1").arg(m_major));
            const QByteArray magic = FS::readBinaryFile(m_archive).left(4);
            FS::ensureDirectoryExists(m_base);
            QString err;
            bool ok = false;
            if (magic.startsWith(QStringLiteral("PK\x03\x04").toUtf8())) {
                ok = FS::extractZip(m_archive, m_base, &err);
            } else if (magic.startsWith(QByteArray("\x1f\x8b", 2))) {
                // tar.gz: extract via system tar (works on macOS/Linux); on Windows
                // zips are used, so this branch never runs there.
                QProcess tar;
                tar.start(QStringLiteral("tar"), {QStringLiteral("-xzf"), m_archive,
                                                  QStringLiteral("-C"), m_base});
                ok = tar.waitForFinished(600000) && tar.exitCode() == 0;
                if (!ok) err = tar.errorString();
            } else {
                err = QStringLiteral("Downloaded archive is not a zip/tar.gz (corrupt?)");
            }
            QFile::remove(m_archive);
            if (!ok) {
                FS::removeDirectoryRecursive(m_base);
                fail(QStringLiteral("JRE extraction failed: %1").arg(err));
                return;
            }
            const RuntimeInfo info = runtimeInfo(m_major);
            if (!info.installed) {
                fail(QStringLiteral("JRE extracted but java binary not found"));
                return;
            }
            succeed();
        }
        QString m_url, m_archive, m_base;
        int m_major;
        std::shared_ptr<Net::NetRequest> m_request;
    };
    return TaskPtr(new InstallTask(url, archivePath, base, major));
}

}  // namespace OpenBlock::Java
