// ui/InstanceWindow.h — tabbed instance editor: Version, Mods, Resource Packs,
// Shader Packs, Worlds, Screenshots, Servers, Settings, Notes, Logs.
#pragma once

#include "../minecraft/Instance.h"

#include <QDialog>

class QListWidget;
class QPlainTextEdit;
class QLineEdit;
class QSpinBox;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTreeWidget;

namespace OpenBlock {

class InstanceWindow : public QDialog {
    Q_OBJECT
   public:
    explicit InstanceWindow(Minecraft::Instance* instance, QWidget* parent = nullptr);

   private Q_SLOTS:
    // Version tab
    void installFabricLoader();
    void installQuiltLoader();
    void refreshVersionView();
    // Mods tab
    void refreshMods();
    void toggleSelectedMods();
    void deleteSelectedMods();
    void openModsFolder();
    // Packs
    void refreshPacks();
    // Worlds
    void refreshWorlds();
    void backupSelectedWorld();
    void deleteSelectedWorld();
    // Screenshots
    void refreshScreenshots();
    void openSelectedScreenshot();
    // Servers
    void refreshServers();
    void addServer();
    void removeServer();
    // Settings tab
    void loadInstanceSettings();
    void saveInstanceSettings();
    // Notes
    void saveNotes();
    // Logs
    void refreshLogs();
    void openCrashReport();

   private:
    void installLoaderCommon(const QString& loaderName, bool fabric);
    void buildUi();
    QWidget* buildVersionTab();
    QWidget* buildModsTab();
    QWidget* buildPacksTab(bool shader);
    QWidget* buildWorldsTab();
    QWidget* buildScreenshotsTab();
    QWidget* buildServersTab();
    QWidget* buildSettingsTab();
    QWidget* buildNotesTab();
    QWidget* buildLogsTab();

    Minecraft::Instance* m_instance;
    // Version
    QTreeWidget* m_components = nullptr;
    QLabel* m_versionInfo = nullptr;
    // Mods
    QListWidget* m_modsList = nullptr;
    QLabel* m_modsSummary = nullptr;
    // Packs
    QListWidget* m_resourceList = nullptr;
    QListWidget* m_shaderList = nullptr;
    // Worlds
    QListWidget* m_worldsList = nullptr;
    // Screenshots
    QListWidget* m_screensList = nullptr;
    // Servers
    QListWidget* m_serversList = nullptr;
    // Settings
    QSpinBox* m_ramMin = nullptr;
    QSpinBox* m_ramMax = nullptr;
    QLineEdit* m_javaArgs = nullptr;
    QComboBox* m_windowSize = nullptr;
    QCheckBox* m_showConsole = nullptr;
    // Notes / logs
    QPlainTextEdit* m_notes = nullptr;
    QPlainTextEdit* m_logView = nullptr;
};

}  // namespace OpenBlock
