// crash/CrashAnalyzer.h — parses crash reports, hs_err logs and console output;
// flags known causes and produces friendly suggestions.
#pragma once

#include <QList>
#include <QString>

namespace OpenBlock::Crash {

enum class Cause {
    None,
    OutOfMemoryHeap,       // java.lang.OutOfMemoryError: Java heap space
    OutOfMemoryMetaspace,  // OutOfMemoryError: Metaspace
    OutOfMemoryDirect,     // OutOfMemoryError: Direct buffer memory
    MissingDependency,     // Fabric "requires X but it is missing" / NoSuchMethod on mod
    IncompatibleMods,      // Fabric mod resolution errors / duplicate mods
    WrongJavaVersion,      // UnsupportedClassVersionError / class file version
    MissingNatives,        // UnsatisfiedLinkError
    GraphicsDriver,        // GLFW init failure / OpenGL errors / GLX
    ModConflictOptiFine,   // OptiFine + Fabric/Quilt known conflict
    CorruptInstallation,   // zip/jar exceptions on core files
    DiskFull,              // IOException: No space left on device
    Unknown
};

struct Finding {
    Cause cause = Cause::None;
    QString title;          // one-line summary
    QString detail;         // matched evidence (short excerpt)
    QStringList suggestions;  // actionable steps
};

class CrashAnalyzer {
   public:
    /// Analyze a crash report file (crash-reports/*.txt) or hs_err_pid*.log.
    static Finding analyzeFile(const QString& path);
    /// Analyze console output (already-collected lines).
    static Finding analyzeText(const QString& text);

    /// Extract the exception headline from a vanilla crash report.
    static QString crashReportHeadline(const QString& crashReportText);

    static QString causeName(Cause c);  // human-readable (for the dialog)
};

}  // namespace OpenBlock::Crash
