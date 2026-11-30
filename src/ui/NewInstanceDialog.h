// ui/NewInstanceDialog.h — Prism-style sidebar dialog: Custom version, Import
// pack (zip), Modrinth search+install, Technic.
#pragma once

#include "../minecraft/InstanceList.h"

#include <QDialog>

class QListWidget;
class QLineEdit;
class QStackedWidget;
class QComboBox;
class QLabel;

namespace OpenBlock {

class NewInstanceDialog : public QDialog {
    Q_OBJECT
   public:
    explicit NewInstanceDialog(Minecraft::InstanceList* instances,
                               QWidget* parent = nullptr);

   private Q_SLOTS:
    void createCustom();
    void importPack();
    void searchModrinth();
    void installModrinthPack();
    void importTechnic();

   private:
    QWidget* buildCustomPage();
    QWidget* buildImportPage();
    QWidget* buildModrinthPage();
    QWidget* buildTechnicPage();

    Minecraft::InstanceList* m_instances;
    QComboBox* m_versionBox = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_importPath = nullptr;
    QLineEdit* m_searchBox = nullptr;
    QListWidget* m_results = nullptr;
    QLabel* m_modrinthStatus = nullptr;
    QString m_packUrl;          // selected Modrinth pack CDN url
    QString m_pendingImportZip; // downloaded pack path
};

}  // namespace OpenBlock
