// ui/MainWindow.h — the main launcher window: toolbar, instance grid with groups,
// right-side actions panel, account selector, launch menu, task panel, offline
// indicator. Prism-style layout.
#pragma once

#include "../accounts/Account.h"
#include "../minecraft/InstanceList.h"

#include <QMainWindow>
#include <QPointer>

class QComboBox;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QLabel;
class QStackedWidget;
class QToolButton;
class QPushButton;

namespace OpenBlock {

namespace Launch {
class LaunchTask;
}

class TaskPanel;
class ConsoleWindow;

class MainWindow : public QMainWindow {
    Q_OBJECT
   public:
    explicit MainWindow(QWidget* parent = nullptr);
    /// CLI-driven startup actions (--launch/--import/--offline).
    void setStartupActions(const QString& launchInstance, const QString& profile,
                           const QString& importFile, bool offlineMode);

   private Q_SLOTS:
    void addInstance();
    void viewFolders();
    void openSettings();
    void openHelp();
    void manageAccounts();
    void launchSelected(bool demo = false);
    void killSelected();
    void editSelected();
    void copySelected();
    void deleteSelected();
    void exportSelected();
    void changeGroupSelected();
    void createShortcutSelected();
    void openInstanceFolder();
    void selectionChanged();
    void updateView();
    void applySearch(const QString& text);
    void switchAccount(int index);
    void onLaunchFinished(bool success);

   private:
    void buildUi();
    void buildToolbar();
    void buildCentral();
    void buildSidePanel();
    void buildStatusBar();
    void refreshAccounts();
    void startLaunch(Minecraft::Instance* instance, const Accounts::Account& account,
                     bool demo);
    QString selectedFolderName() const;
    QListWidget* currentListView() const;

    Minecraft::InstanceList* m_instances = nullptr;
    QComboBox* m_accountBox = nullptr;
    QLineEdit* m_searchBox = nullptr;
    QListWidget* m_gridView = nullptr;
    QListWidget* m_listView = nullptr;
    QStackedWidget* m_viewStack = nullptr;
    QWidget* m_sidePanel = nullptr;
    QLabel* m_instanceTitle = nullptr;
    QLabel* m_instanceInfo = nullptr;
    QListWidget* m_taskSummary = nullptr;
    TaskPanel* m_taskPanel = nullptr;
    QToolButton* m_launchButton = nullptr;
    QLabel* m_offlineIndicator = nullptr;
    ConsoleWindow* m_console = nullptr;
    QPointer<Launch::LaunchTask> m_runningLaunch;
};

}  // namespace OpenBlock
