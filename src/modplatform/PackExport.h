// modplatform/PackExport.h — instance export: Modrinth format, CurseForge
// manifest, native air-gap bundle.
#pragma once

#include <QString>
#include <QStringList>

namespace OpenBlock::ModPlatform {

class PackExport {
   public:
    enum class Format { NativeBundle, Modrinth, CurseForge };

    struct Options {
        QString instancePath;
        Format format = Format::NativeBundle;
        QString outputPath;       // zip target
        // Modrinth/CF exports exclude libraries/assets by design; native includes all.
        QStringList warnings;
    };

    /// Perform the export; returns false + sets options.warnings/error.
    static bool exportInstance(Options options, QString* error = nullptr);
};

}  // namespace OpenBlock::ModPlatform
