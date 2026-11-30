// core/UpdateChecker.h — opt-in update check against GitHub releases (no
// telemetry; only an API GET when enabled).
#pragma once

#include "../core/Task.h"

#include <QObject>
#include <QString>

namespace OpenBlock {

class UpdateChecker : public QObject {
    Q_OBJECT
   public:
    /// repo: "owner/name" (from OPENBLOCK_UPDATE_REPO at build time).
    static QString configuredRepo();

    /// Blocking check; returns the latest release tag + changelog URL when a
    /// version newer than `currentVersion` exists.
    static bool check(const QString& currentVersion, QString* latestTagOut,
                      QString* releaseUrlOut, QString* errorOut = nullptr);

    /// Compare dotted version strings: -1 a<b, 0 equal, 1 a>b.
    static int compareVersions(const QString& a, const QString& b);
};

}  // namespace OpenBlock
