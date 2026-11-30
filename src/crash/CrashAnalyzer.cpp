// crash/CrashAnalyzer.cpp
#include "CrashAnalyzer.h"

#include "../core/FileSystem.h"

#include <QRegularExpression>

namespace OpenBlock::Crash {

namespace {

struct Pattern {
    Cause cause;
    QRegularExpression regex;
    const char* title;
    const char* suggestions;  // '|'-separated
};

const Pattern kPatterns[] = {
    {Cause::OutOfMemoryHeap,
     QRegularExpression(QStringLiteral("java\\.lang\\.OutOfMemoryError: Java heap space")),
     "The game ran out of memory (Java heap space)",
     "Increase the maximum memory for this instance (Edit → Settings → Maximum "
     "memory, e.g. 4096 MiB)|Close other memory-hungry programs|Remove heavy "
     "shaders/mods if installed"},
    {Cause::OutOfMemoryMetaspace,
     QRegularExpression(QStringLiteral("java\\.lang\\.OutOfMemoryError: Metaspace")),
     "The game ran out of class memory (Metaspace)",
     "Add the JVM argument -XX:MaxMetaspaceSize=512m in the instance settings"},
    {Cause::OutOfMemoryDirect,
     QRegularExpression(QStringLiteral("java\\.lang\\.OutOfMemoryError: Direct buffer memory")),
     "The game ran out of direct buffer memory",
     "Increase maximum memory|Reduce render distance and shader quality"},
    {Cause::MissingDependency,
     QRegularExpression(
         QStringLiteral("Mod file .*? requires .*?|"
                        "requires ['\"]?[^'\"]+['\"]? but it is missing|"
                        "ModResolutionException: .*?|"
                        "Missing or unsupported mandatory dependencies")),
     "A required mod dependency is missing",
     "Open the Mods tab and install the missing dependency (Modrinth/CurseForge "
     "browsers)|Check that all mods are for the same Minecraft version"},
    {Cause::IncompatibleMods,
     QRegularExpression(QStringLiteral("Incompatible mod set!|"
                                       "Duplicate mod .*?|"
                                       "Mod .*? indicates it is client-side only")),
     "Mods are incompatible with each other",
     "Remove or update the conflicting mods listed above|Check each mod's "
     "supported Minecraft version and loader"},
    {Cause::WrongJavaVersion,
     QRegularExpression(QStringLiteral("UnsupportedClassVersionError|"
                                       "has been compiled by a more recent version of the "
                                       "Java Runtime|"
                                       "Unsupported major\\.minor version")),
     "The Java version is wrong for this Minecraft version",
     "Let the launcher pick the right Java automatically (Settings → Minecraft → "
     "clear the Java path override)|Install Java 8/17/21 as required by the game "
     "version"},
    {Cause::MissingNatives,
     QRegularExpression(QStringLiteral("UnsatisfiedLinkError|no lwjgl in java\\.library\\.path")),
     "Native libraries failed to load",
     "Re-run the instance so the launcher re-extracts natives|Check that the "
     "instance was not moved manually"},
    {Cause::GraphicsDriver,
     QRegularExpression(QStringLiteral("GLFW error|Failed to initialize GLFW|"
                                       "GLX: Failed to create context|"
                                       "org\\.lwjgl\\.opengl\\.GLException")),
     "The graphics driver or display failed",
     "Update your graphics drivers|For hybrid graphics laptops, force the discrete "
     "GPU (wrapper command)|On Linux, ensure a working GL/GPU stack"},
    {Cause::ModConflictOptiFine,
     QRegularExpression(QStringLiteral("(?i)(optifine.*fabric|fabric.*optifine)")),
     "OptiFine conflicts with Fabric/Quilt loaders",
     "Remove OptiFine from a Fabric/Quilt instance|Use an OptiFine-compatible "
     "alternative (e.g. Sodium + Lithium + OptiFabric is not supported either)"},
    {Cause::CorruptInstallation,
     QRegularExpression(QStringLiteral("ZipException: error in opening zip file|"
                                       "InvalidPathException|ClassNotFound: net\\.minecraft")),
     "Game files appear corrupt",
     "Use Edit → 'Verify files' so the launcher re-downloads corrupt jars|Delete "
     "the instance and re-create it"},
    {Cause::DiskFull,
     QRegularExpression(QStringLiteral("No space left on device")),
     "The disk is full",
     "Free disk space on the drive holding the launcher data folder"},
};

QString firstMatch(const QString& text, const QRegularExpression& re) {
    const QRegularExpressionMatch m = re.match(text);
    return m.hasMatch() ? m.captured(0) : QString();
}

}  // namespace

QString CrashAnalyzer::crashReportHeadline(const QString& crashReportText) {
    // "---- Minecraft Crash Report ----" … "Description: <line>"
    static const QRegularExpression desc(
        QStringLiteral("Description: (.+)"), QRegularExpression::MultilineOption);
    const QRegularExpressionMatch m = desc.match(crashReportText);
    if (m.hasMatch()) return m.captured(1).trimmed();
    // Exception line fallback.
    static const QRegularExpression exc(QStringLiteral("([\\w.$]+(Exception|Error): [^\\n]+)"));
    const QRegularExpressionMatch m2 = exc.match(crashReportText);
    return m2.hasMatch() ? m2.captured(1).left(200) : QString();
}

Finding CrashAnalyzer::analyzeText(const QString& text) {
    Finding best;
    for (const Pattern& p : kPatterns) {
        const QString hit = firstMatch(text, p.regex);
        if (hit.isEmpty()) continue;
        if (best.cause == Cause::None) {
            best.cause = p.cause;
            best.title = QString::fromUtf8(p.title);
            best.detail = hit.left(300);
            const QStringList steps =
                QString::fromUtf8(p.suggestions).split(u'|');
            best.suggestions = steps;
        }
    }
    // A vanilla crash report headline sharpens the summary.
    const QString headline = crashReportHeadline(text);
    if (!headline.isEmpty() && best.cause != Cause::None) {
        best.detail = headline + QStringLiteral("\n") + best.detail.left(200);
    }
    return best;
}

Finding CrashAnalyzer::analyzeFile(const QString& path) {
    const QString text = FS::readTextFile(path);
    if (text.isEmpty()) return {};
    return analyzeText(text);
}

QString CrashAnalyzer::causeName(Cause c) {
    switch (c) {
        case Cause::None: return QStringLiteral("No known cause");
        case Cause::OutOfMemoryHeap: return QStringLiteral("Out of memory (heap)");
        case Cause::OutOfMemoryMetaspace: return QStringLiteral("Out of memory (Metaspace)");
        case Cause::OutOfMemoryDirect: return QStringLiteral("Out of memory (direct buffers)");
        case Cause::MissingDependency: return QStringLiteral("Missing mod dependency");
        case Cause::IncompatibleMods: return QStringLiteral("Incompatible mods");
        case Cause::WrongJavaVersion: return QStringLiteral("Wrong Java version");
        case Cause::MissingNatives: return QStringLiteral("Missing native libraries");
        case Cause::GraphicsDriver: return QStringLiteral("Graphics/driver problem");
        case Cause::ModConflictOptiFine: return QStringLiteral("OptiFine conflict");
        case Cause::CorruptInstallation: return QStringLiteral("Corrupt installation");
        case Cause::DiskFull: return QStringLiteral("Disk full");
        case Cause::Unknown: return QStringLiteral("Unknown cause");
    }
    return QStringLiteral("Unknown cause");
}

}  // namespace OpenBlock::Crash
