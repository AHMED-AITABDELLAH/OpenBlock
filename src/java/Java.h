// java/Java.h — JVM discovery, compatibility checking and runtime auto-download.
#pragma once

#include "../core/Task.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

class QProcess;

namespace OpenBlock::Java {

struct JavaInstall {
    QString path;        // path to the java executable
    QString version;     // e.g. "17.0.10"
    int major = 0;       // 8, 11, 17, 21, ...
    bool is64Bit = true;
    QString vendor;      // e.g. "Temurin", "Oracle", "OpenJDK"
    QString homeDir;     // JAVA_HOME of this install (parent of bin/)
    bool isValid() const { return !path.isEmpty() && major > 0; }
};

/// Runs a java binary with -XshowSettings:properties -version and parses the result.
class JavaChecker : public QObject {
    Q_OBJECT
   public:
    struct Result {
        bool ok = false;
        JavaInstall install;
        QString errorText;
    };
    /// Blocking check (short timeout) — for tests/tools; UI uses checkTask().
    static Result check(const QString& javaPath, int timeoutMs = 15000);
};

/// Discovers installed JVMs (paths, JAVA_HOME, registry, SDKMAN, Homebrew, Flatpak).
class JavaDiscovery {
   public:
    static QList<JavaInstall> scanAll();
    static QList<JavaInstall> scanCommonPaths();
    static QList<JavaInstall> scanEnvironment();      // JAVA_HOME, PATH
    static QList<JavaInstall> scanWindowsRegistry();  // HKLM JavaSoft keys
    static QList<JavaInstall> scanSdkman();
    static QList<JavaInstall> scanHomebrew();
    static QList<JavaInstall> scanAdoptiumDirs();     // ~/.jdks, /usr/lib/jvm, ...
    /// Deduplicate by canonical path, keep highest version.
    static QList<JavaInstall> dedupe(const QList<JavaInstall>& installs);
};

/// Minecraft <-> Java compatibility rules + memory suggestions.
class JavaCompat {
   public:
    /// Minimum Java major version required for a Minecraft version id
    /// (e.g. "1.20.4" -> 17, "1.20.5" -> 21, "1.16.5" -> 8, "1.17.1" -> 16).
    static int requiredMajor(const QString& mcVersion);
    /// Whether the install satisfies the requirement (exact major >= required and
    /// not absurdly newer — warn level).
    enum class Verdict { Ok, TooOld, TooNew, BitnessMismatch, Unknown };
    static Verdict verdict(const JavaInstall& install, int requiredMajor);
    static QString verdictMessage(Verdict v, const JavaInstall& install, int requiredMajor);
    /// Suggested heap size in MiB (Prism-like heuristic).
    static qint64 suggestedMemoryMiB(qint64 systemRamBytes);
};

/// Downloads and manages launcher-owned JREs under Paths::runtimeDir(major).
class RuntimeManager {
   public:
    struct RuntimeInfo {
        int major = 0;
        QString javaPath;  // executable path when installed
        bool installed = false;
    };
    static RuntimeInfo runtimeInfo(int major);
    /// Task that downloads + extracts the correct Temurin JRE (Adoptium API v3)
    /// into Paths::runtimeDir(major). Verifies the archive, cleans partial state.
    static TaskPtr installTask(int major, const QString& osName, const QString& arch);
    /// Adoptium download URL for a major version (exposed for tests).
    static QString adoptiumUrl(int major, const QString& osName, const QString& arch);
};

}  // namespace OpenBlock::Java
