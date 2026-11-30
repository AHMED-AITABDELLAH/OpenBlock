// ui/ThemeManager.cpp
#include "ThemeManager.h"

#include "../core/FileSystem.h"

#include <QApplication>
#include <QPalette>

namespace OpenBlock {

ThemeManager& ThemeManager::instance() {
    static ThemeManager mgr;
    return mgr;
}

QString ThemeManager::baseStyleSheet(const QString& accent, bool dark) {
    const QString bg = dark ? QStringLiteral("#1e2126") : QStringLiteral("#f4f5f7");
    const QString surface = dark ? QStringLiteral("#262a31") : QStringLiteral("#ffffff");
    const QString text = dark ? QStringLiteral("#d6d9de") : QStringLiteral("#22252a");
    const QString border = dark ? QStringLiteral("#33383f") : QStringLiteral("#c9cdd4");
    const QString sel = accent.isEmpty() ? QStringLiteral("#3d78d8") : accent;
    return QStringLiteral(
               "QWidget { background: %1; color: %2; }"
               "QListWidget, QTreeWidget, QPlainTextEdit, QLineEdit, QComboBox, QSpinBox { "
               "background: %3; border: 1px solid %4; border-radius: 4px; padding: 2px; }"
               "QListWidget::item:selected, QTreeWidget::item:selected { background: %5; }"
               "QPushButton { background: %3; border: 1px solid %4; border-radius: 4px; "
               "padding: 5px 12px; }"
               "QPushButton:hover { border-color: %5; }"
               "QPushButton:pressed { background: %4; }"
               "QToolButton { border: none; padding: 4px 8px; }"
               "QProgressBar { border: 1px solid %4; border-radius: 3px; background: %3; }"
               "QProgressBar::chunk { background: %5; }"
               "QTabWidget::pane { border: 1px solid %4; }"
               "QTabBar::tab { padding: 6px 14px; }"
               "QTabBar::tab:selected { color: %5; font-weight: bold; }")
        .arg(bg, text, surface, border, sel);
}

void ThemeManager::apply(const QString& theme, const QString& accentColor,
                         const QString& extraQssPath) {
    const bool dark = theme == QStringLiteral("dark");
    QString qss = baseStyleSheet(accentColor, dark);
    if (!extraQssPath.isEmpty() && FS::isFile(extraQssPath)) {
        qss += QStringLiteral("\n") + FS::readTextFile(extraQssPath);
    }
    qApp->setStyleSheet(qss);

    // High-contrast-friendly palette for system theme consistency.
    QPalette pal = qApp->palette();
    if (dark) {
        pal.setColor(QPalette::Window, QColor(0x1e, 0x21, 0x26));
        pal.setColor(QPalette::WindowText, QColor(0xd6, 0xd9, 0xde));
        pal.setColor(QPalette::Base, QColor(0x26, 0x2a, 0x31));
        pal.setColor(QPalette::Text, QColor(0xd6, 0xd9, 0xde));
        pal.setColor(QPalette::Highlight, QColor(0x3d, 0x78, 0xd8));
    }
    qApp->setPalette(pal);
}

void ThemeManager::applyLocaleDirection(const QString& languageCode) {
    if (languageCode.startsWith(QStringLiteral("ar"))) {
        qApp->setLayoutDirection(Qt::RightToLeft);
    } else {
        qApp->setLayoutDirection(Qt::LeftToRight);
    }
}

}  // namespace OpenBlock
