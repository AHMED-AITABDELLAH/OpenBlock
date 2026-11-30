// core/Paths.h — PathService: the single source of truth for every application path.
#pragma once

#include <QString>
#include <QStringList>

namespace OpenBlock {

/// Resolved once at startup (main/CLI), then read-only everywhere.
class Paths {
   public:
    enum class DataRoot { Portable, SystemData, CustomDir };

    /// Compute the data root. `commandLineDir` overrides everything.
    /// Portable mode: a "portable.txt" next to the executable.
    static void initialize(const QString& commandLineDir = {});
    static bool isPortable();
    static DataRoot rootKind();
    static QString root();  // data root (instances/, cache/, ... live here)

    // --- fixed layout (under root) ---
    static QString settingsFile();
    static QString accountsFile();
    static QString instancesDir();
    static QString instanceDir(const QString& folderName);
    static QString cacheDir();
    static QString metaCacheDir();      // version manifests & version JSONs (URL cache)
    static QString assetObjectsDir();   // hashed asset store (objects/<xx>/<hash>)
    static QString assetVirtualDir();   // virtual/legacy mapped assets
    static QString assetIndexesDir();   // raw asset index jsons
    static QString librariesDir();      // shared libraries store
    static QString runtimesDir();       // auto-downloaded Java runtimes
    static QString runtimeDir(int majorVersion);
    static QString iconsDir();          // user instance icons
    static QString themesDir();
    static QString logsDir();
    static QString skinsDir();          // offline skin files
    static QString screenshotsDir();    // shared screenshots home (per-instance elsewhere)
    static QString tmpDir();            // scratch, cleaned on start
    static QString logFile();           // launcher's own rotating log

    // --- app-dir-relative resources (works in portable mode too) ---
    static QString appDir();

    /// Wipe the scratch directory (called at startup; safe).
    static void cleanTmpDir();

    /// Directory layout validity check — returns errors when root cannot be used.
    static QStringList validateLayout();
};

}  // namespace OpenBlock
