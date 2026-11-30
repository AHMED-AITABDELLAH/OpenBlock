// ui/SettingsDialog.h — global settings dialog (general/network/java/minecraft pages).
#pragma once

#include <QDialog>

class QSpinBox;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QLabel;

namespace OpenBlock {

class SettingsDialog : public QDialog {
    Q_OBJECT
   public:
    explicit SettingsDialog(QWidget* parent = nullptr);
    void accept() override;

   private:
    void load();

    // General
    QComboBox* m_theme = nullptr;
    QLabel* m_portableNote = nullptr;
    // Network
    QCheckBox* m_forceOffline = nullptr;
    QSpinBox* m_timeout = nullptr;
    QSpinBox* m_retries = nullptr;
    QComboBox* m_proxyType = nullptr;
    QLineEdit* m_proxyHost = nullptr;
    QSpinBox* m_proxyPort = nullptr;
    QLineEdit* m_userAgent = nullptr;
    // Minecraft / Java
    QSpinBox* m_ramMin = nullptr;
    QSpinBox* m_ramMax = nullptr;
    QLineEdit* m_javaPath = nullptr;
};

}  // namespace OpenBlock
