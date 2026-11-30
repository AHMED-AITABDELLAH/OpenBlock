// core/Paths.cpp
#include "Paths.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include "FileSystem.h"

namespace OpenBlock {

namespace {
struct PathsState {
    QString root;
    Paths::DataRoot kind = Paths::DataRoot::SystemData;
    bool initialized = false;
};
PathsState& state() {
    static PathsState s;
    return s;
}
}  // namespace

void Paths::initialize(const QString& commandLineDir) {
    auto& s = state();
    s.initialized = true;

    if (!commandLineDir.isEmpty()) {
        s.root = QDir().absoluteFilePath(commandLineDir);
        s.kind = DataRoot::CustomDir;
    } else {
        const QString exeDir = appDir();
        const QString portableMarker = exeDir + QStringLiteral("/portable.txt");
        if (QFileInfo::exists(portableMarker)) {
            s.root = exeDir;
            s.kind = DataRoot::Portable;
        } else {
#ifdef Q_OS_WIN
            s.root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#elif defined(Q_OS_MACOS)
            s.root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#else
            const QString dataHome = qEnvironmentVariable("XDG_DATA_HOME");
            s.root = dataHome.isEmpty()
                         ? QDir::homePath() + QStringLiteral("/.local/share/openblock")
                         : dataHome + QStringLiteral("/openblock");
#endif
            s.kind = DataRoot::SystemData;
        }
    }

    // Create the base layout up-front (best effort; validateLayout reports failures).
    for (const QString& dir :
         {instancesDir(), cacheDir(), metaCacheDir(), assetObjectsDir(), assetVirtualDir(),
          assetIndexesDir(), librariesDir(), runtimesDir(), iconsDir(), themesDir(), logsDir(),
          skinsDir(), tmpDir()}) {
        FS::ensureDirectoryExists(dir);
    }
    FS::removeDirectoryRecursive(tmpDir());
    FS::ensureDirectoryExists(tmpDir());
}

bool Paths::isPortable() { return state().kind == DataRoot::Portable; }
Paths::DataRoot Paths::rootKind() { return state().kind; }
QString Paths::root() {
    if (!state().initialized) {
        qWarning() << "Paths::root() used before initialize()";
        initialize();
    }
    return state().root;
}

QString Paths::settingsFile() { return root() + QStringLiteral("/settings.json"); }
QString Paths::accountsFile() { return root() + QStringLiteral("/accounts.json"); }
QString Paths::instancesDir() { return root() + QStringLiteral("/instances"); }
QString Paths::instanceDir(const QString& folderName) {
    return instancesDir() + u'/' + folderName;
}
QString Paths::cacheDir() { return root() + QStringLiteral("/cache"); }
QString Paths::metaCacheDir() { return cacheDir() + QStringLiteral("/meta"); }
QString Paths::assetObjectsDir() { return cacheDir() + QStringLiteral("/objects"); }
QString Paths::assetVirtualDir() { return cacheDir() + QStringLiteral("/virtual"); }
QString Paths::assetIndexesDir() { return cacheDir() + QStringLiteral("/indexes"); }
QString Paths::librariesDir() { return cacheDir() + QStringLiteral("/libraries"); }
QString Paths::runtimesDir() { return root() + QStringLiteral("/runtimes"); }
QString Paths::runtimeDir(int majorVersion) {
    return runtimesDir() + QStringLiteral("/jre-%1").arg(majorVersion);
}
QString Paths::iconsDir() { return root() + QStringLiteral("/icons"); }
QString Paths::themesDir() { return root() + QStringLiteral("/themes"); }
QString Paths::logsDir() { return root() + QStringLiteral("/logs"); }
QString Paths::skinsDir() { return root() + QStringLiteral("/skins"); }
QString Paths::screenshotsDir() { return root() + QStringLiteral("/screenshots"); }
QString Paths::tmpDir() { return root() + QStringLiteral("/tmp"); }
QString Paths::logFile() { return logsDir() + QStringLiteral("/openblock.log"); }

QString Paths::appDir() {
    return QCoreApplication::applicationDirPath().isEmpty()
               ? QString()
               : QCoreApplication::applicationDirPath();
}

void Paths::cleanTmpDir() { FS::removeDirectoryRecursive(tmpDir()); FS::ensureDirectoryExists(tmpDir()); }

QStringList Paths::validateLayout() {
    QStringList errors;
    if (state().root.isEmpty()) errors << QStringLiteral("Data root is not set");
    if (!FS::ensureDirectoryExists(state().root))
        errors << QStringLiteral("Cannot create data root: %1").arg(state().root);
    return errors;
}

}  // namespace OpenBlock
