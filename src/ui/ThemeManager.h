// ui/ThemeManager.h — light/dark/system themes + accent colour + custom QSS.
#pragma once

#include <QObject>
#include <QString>

namespace OpenBlock {

class ThemeManager : public QObject {
    Q_OBJECT
   public:
    static ThemeManager& instance();

    /// theme: "system" | "light" | "dark"; accent: "#rrggbb"; extraQss: user file.
    static void apply(const QString& theme, const QString& accentColor,
                      const QString& extraQssPath);

    /// RTL layout direction for Arabic locales.
    static void applyLocaleDirection(const QString& languageCode);

   private:
    static QString baseStyleSheet(const QString& accent, bool dark);
};

}  // namespace OpenBlock
