// ui/MainWindow.cpp — main launcher window (Prism-style layout).
#include "MainWindow.h"

#include "AppConfig.h"
#include "ConsoleWindow.h"
#include "InstanceWindow.h"
#include "NewInstanceDialog.h"
#include "FirstRunWizard.h"
#include "SettingsDialog.h"
#include "ThemeManager.h"
#include "TaskPanel.h"

#include "accounts/Account.h"
#include "core/FileSystem.h"
#include "core/Logging.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "launch/LaunchTask.h"
#include "minecraft/Manifest.h"
#include "net/Net.h"

#include <QApplication>
#include <QToolBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace OpenBlock {

using Minecraft::Instance;

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(QString::fromUtf8(OPENBLOCK_APP_NAME));
    resize(1020, 660);

    // Global settings wiring for per-instance override fallback.
    static Settings* globalSettings = nullptr;
    if (!globalSettings) {
        globalSettings = new Settings(Paths::settingsFile(), nullptr, this);
        const bool loaded = globalSettings->load();
        if (!loaded) OBLOG_WARN("settings", QStringLiteral("Settings file corrupt — defaults used"));
        Minecraft::SetAppSettings(globalSettings);
    }

    // Apply settings-side global network behaviour.
    Net::NetJob::setForcedOffline(
        Minecraft::AppSettings()->getBool(QStringLiteral("network/forceOfflineMode")));
    Net::NetJob::setDefaults(
        Minecraft::AppSettings()->getInt(QStringLiteral("network/timeoutMs"), 20000),
        Minecraft::AppSettings()->getInt(QStringLiteral("network/retries"), 2));

    m_instances = new Minecraft::InstanceList(this);
    connect(m_instances, &Minecraft::InstanceList::instancesChanged, this,
            &MainWindow::updateView);
    m_console = new ConsoleWindow(nullptr);

    // Theme + language (RTL for Arabic).
    Settings* st = Minecraft::AppSettings();
    if (st) {
        ThemeManager::apply(st->getString(QStringLiteral("ui/theme"), QStringLiteral("system")),
                            st->getString(QStringLiteral("ui/accentColor")),
                            st->getString(QStringLiteral("ui/customQss")));
        ThemeManager::applyLocaleDirection(
            st->getString(QStringLiteral("general/language"), QStringLiteral("en")));
    }

    buildUi();
    m_instances->load();
    refreshAccounts();

    // First-run wizard when the settings file is absent (fresh install).
    if (!FS::isFile(Paths::settingsFile())) {
        FirstRunWizard wizard;
        if (wizard.exec() == QDialog::Accepted) {
            if (st) {
                ThemeManager::apply(
                    st->getString(QStringLiteral("ui/theme"), QStringLiteral("system")),
                    st->getString(QStringLiteral("ui/accentColor")),
                    st->getString(QStringLiteral("ui/customQss")));
            }
            m_instances->load();
            refreshAccounts();
        }
    }

    // Kick a background manifest refresh (stale cache is served when offline).
    TaskManager::instance().addTask(Minecraft::MojangManifest::fetchTask(),
                                    tr("Refresh version manifest"));

    // Offline indicator wiring.
    auto& monitor = Net::NetworkStatusMonitor::instance();
    monitor.setHardOffline(Net::NetJob::isForcedOffline());
    monitor.startMonitoring(30);
    connect(&monitor, &Net::NetworkStatusMonitor::onlineStateChanged, this,
            [this](bool online) {
                m_offlineIndicator->setText(Net::NetJob::isForcedOffline()
                                                ? tr("Offline (forced)")
                                                : (online ? tr("Online") : tr("Offline")));
            });
    m_offlineIndicator->setText(Net::NetJob::isForcedOffline() || !monitor.online()
                                    ? tr("Offline")
                                    : tr("Online"));
}

void MainWindow::buildUi() {
    buildCentral();
    buildToolbar();
    buildSidePanel();
    buildStatusBar();
}

void MainWindow::buildToolbar() {
    auto* tb = addToolBar(tr("Main"));
    tb->setMovable(false);
    tb->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);

    auto* addBtn = new QToolButton(this);
    addBtn->setText(tr("Add Instance"));
    addBtn->setIcon(style()->standardIcon(QStyle::SP_FileDialogNewFolder));
    addBtn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    connect(addBtn, &QToolButton::clicked, this, &MainWindow::addInstance);
    tb->addWidget(addBtn);

    auto* foldersBtn = new QToolButton(this);
    foldersBtn->setText(tr("Folders"));
    foldersBtn->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
    foldersBtn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    connect(foldersBtn, &QToolButton::clicked, this, &MainWindow::viewFolders);
    tb->addWidget(foldersBtn);

    auto* settingsBtn = new QToolButton(this);
    settingsBtn->setText(tr("Settings"));
    settingsBtn->setIcon(style()->standardIcon(QStyle::SP_ComputerIcon));
    settingsBtn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    connect(settingsBtn, &QToolButton::clicked, this, &MainWindow::openSettings);
    tb->addWidget(settingsBtn);

    auto* helpBtn = new QToolButton(this);
    helpBtn->setText(tr("Help"));
    helpBtn->setIcon(style()->standardIcon(QStyle::SP_DialogHelpButton));
    helpBtn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    connect(helpBtn, &QToolButton::clicked, this, &MainWindow::openHelp);
    tb->addWidget(helpBtn);

    // Search box.
    m_searchBox = new QLineEdit(this);
    m_searchBox->setPlaceholderText(tr("Search…"));
    m_searchBox->setClearButtonEnabled(true);
    m_searchBox->setMaximumWidth(220);
    tb->addWidget(m_searchBox);
    connect(m_searchBox, &QLineEdit::textChanged, this, &MainWindow::applySearch);

    tb->addSeparator();

    // Account selector.
    tb->addWidget(new QLabel(tr("Account:"), this));
    m_accountBox = new QComboBox(this);
    m_accountBox->setMinimumWidth(160);
    tb->addWidget(m_accountBox);
    connect(m_accountBox, &QComboBox::activated, this, &MainWindow::switchAccount);
    auto* accountsBtn = new QToolButton(this);
    accountsBtn->setText(tr("Manage"));
    accountsBtn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    connect(accountsBtn, &QToolButton::clicked, this, &MainWindow::manageAccounts);
    tb->addWidget(accountsBtn);

    tb->addSeparator();

    // Launch split button: main click launches; menu offers demo/kill.
    m_launchButton = new QToolButton(this);
    m_launchButton->setText(tr("Launch"));
    m_launchButton->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
    m_launchButton->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    m_launchButton->setPopupMode(QToolButton::MenuButtonPopup);
    auto* launchMenu = new QMenu(m_launchButton);
    launchMenu->addAction(tr("Launch demo mode"), this, [this] { launchSelected(true); });
    launchMenu->addSeparator();
    launchMenu->addAction(tr("Kill running game"), this, &MainWindow::killSelected);
    m_launchButton->setMenu(launchMenu);
    connect(m_launchButton, &QToolButton::clicked, this, [this] { launchSelected(false); });
    tb->addWidget(m_launchButton);
}

void MainWindow::buildCentral() {
    auto* central = new QWidget(this);
    auto* layout = new QHBoxLayout(central);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(10);

    // Views stack: grid (icons) / list.
    m_viewStack = new QStackedWidget(central);
    m_gridView = new QListWidget(m_viewStack);
    m_gridView->setViewMode(QListWidget::IconMode);
    m_gridView->setIconSize(QSize(96, 48));
    m_gridView->setGridSize(QSize(120, 110));
    m_gridView->setResizeMode(QListWidget::Adjust);
    m_gridView->setWordWrap(true);
    m_gridView->setDragDropMode(QListWidget::InternalMove);
    m_listView = new QListWidget(m_viewStack);
    m_listView->setDragDropMode(QListWidget::InternalMove);
    m_viewStack->addWidget(m_gridView);
    m_viewStack->addWidget(m_listView);
    for (QListWidget* view : {m_gridView, m_listView}) {
        connect(view, &QListWidget::itemSelectionChanged, this, &MainWindow::selectionChanged);
        connect(view, &QListWidget::itemDoubleClicked, this,
                [this](QListWidgetItem*) { launchSelected(false); });
        view->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(view, &QListWidget::customContextMenuRequested, this,
                [this, view](const QPoint& pos) {
                    const QListWidgetItem* item = view->itemAt(pos);
                    if (!item) return;
                    QMenu menu(this);
                    menu.addAction(tr("Launch"), this, [this] { launchSelected(false); });
                    menu.addAction(tr("Kill"), this, &MainWindow::killSelected);
                    menu.addSeparator();
                    menu.addAction(tr("Change group…"), this, &MainWindow::changeGroupSelected);
                    menu.addAction(tr("Open folder"), this, &MainWindow::openInstanceFolder);
                    menu.addAction(tr("Export…"), this, &MainWindow::exportSelected);
                    menu.addAction(tr("Copy"), this, &MainWindow::copySelected);
                    menu.addAction(tr("Create shortcut"), this,
                                   &MainWindow::createShortcutSelected);
                    menu.addSeparator();
                    menu.addAction(tr("Delete"), this, &MainWindow::deleteSelected);
                    menu.exec(view->mapToGlobal(pos));
                });
    }
    layout->addWidget(m_viewStack, 1);
    setCentralWidget(central);
}

void MainWindow::buildSidePanel() {
    m_sidePanel = new QWidget(this);
    m_sidePanel->setFixedWidth(220);
    auto* layout = new QVBoxLayout(m_sidePanel);
    layout->setContentsMargins(0, 0, 0, 0);
    m_instanceTitle = new QLabel(tr("No instance selected"), m_sidePanel);
    m_instanceTitle->setWordWrap(true);
    m_instanceTitle->setStyleSheet(QStringLiteral("font-weight: bold; font-size: 13px;"));
    layout->addWidget(m_instanceTitle);
    m_instanceInfo = new QLabel(QString(), m_sidePanel);
    m_instanceInfo->setWordWrap(true);
    m_instanceInfo->setStyleSheet(QStringLiteral("color: #888;"));
    layout->addWidget(m_instanceInfo);

    const QStringList actions = {tr("Launch"), tr("Kill"),   tr("Export…"),
                                 tr("Copy"),   tr("Delete"), tr("Create shortcut")};
    for (const QString& name : actions) {
        auto* btn = new QPushButton(name, m_sidePanel);
        layout->addWidget(btn);
        if (name == tr("Launch"))
            connect(btn, &QPushButton::clicked, this, [this] { launchSelected(false); });
        else if (name == tr("Kill"))
            connect(btn, &QPushButton::clicked, this, &MainWindow::killSelected);
        else if (name == tr("Export…"))
            connect(btn, &QPushButton::clicked, this, &MainWindow::exportSelected);
        else if (name == tr("Copy"))
            connect(btn, &QPushButton::clicked, this, &MainWindow::copySelected);
        else if (name == tr("Delete"))
            connect(btn, &QPushButton::clicked, this, &MainWindow::deleteSelected);
        else if (name == tr("Create shortcut"))
            connect(btn, &QPushButton::clicked, this, &MainWindow::createShortcutSelected);
    }
    layout->addStretch(1);

    // Task summary.
    auto* taskHeader = new QLabel(tr("Tasks"), m_sidePanel);
    taskHeader->setStyleSheet(QStringLiteral("font-weight: bold; color: #888;"));
    layout->addWidget(taskHeader);
    m_taskSummary = new QListWidget(m_sidePanel);
    m_taskSummary->setMaximumHeight(140);
    m_taskSummary->setFrameShape(QFrame::NoFrame);
    layout->addWidget(m_taskSummary);
    connect(&TaskManager::instance(), &TaskManager::taskAdded, this,
            [this](const QString& title) { m_taskSummary->addItem(title); });
    connect(&TaskManager::instance(), &TaskManager::taskFinished, this, [this](bool) {
        if (m_taskSummary->count() > 0) delete m_taskSummary->takeItem(0);
    });

    if (centralWidget() && centralWidget()->layout()) {
        static_cast<QHBoxLayout*>(centralWidget()->layout())->addWidget(m_sidePanel);
    }
}

void MainWindow::buildStatusBar() {
    m_offlineIndicator = new QLabel(tr("Online"), this);
    statusBar()->addPermanentWidget(m_offlineIndicator);
}

// ---------------------------------------------------------------- views ----
QString MainWindow::selectedFolderName() const {
    QListWidget* view = currentListView();
    if (!view || view->selectedItems().isEmpty()) return {};
    return view->selectedItems().first()->data(Qt::UserRole).toString();
}

QListWidget* MainWindow::currentListView() const {
    return m_viewStack->currentIndex() == 0 ? m_gridView : m_listView;
}

void MainWindow::updateView() {
    const QString search = m_searchBox ? m_searchBox->text() : QString();
    for (QListWidget* view : {m_gridView, m_listView}) {
        view->clear();
        for (Instance* inst : m_instances->instances()) {
            if (!search.isEmpty() &&
                !inst->name().contains(search, Qt::CaseInsensitive) &&
                !inst->id().contains(search, Qt::CaseInsensitive) &&
                !inst->group().contains(search, Qt::CaseInsensitive))
                continue;
            auto* item = new QListWidgetItem(inst->name(), view);
            item->setData(Qt::UserRole, inst->folderName());
            item->setData(Qt::UserRole + 1, inst->id());
            item->setIcon(style()->standardIcon(QStyle::SP_ComputerIcon));
            item->setToolTip(QStringLiteral("%1\n%2").arg(inst->id(), inst->folderPath()));
            if (view == m_listView) {
                item->setText(QStringLiteral("%1 — %2").arg(inst->name(), inst->id()));
            }
        }
    }
    selectionChanged();
}

void MainWindow::selectionChanged() {
    const QString folder = selectedFolderName();
    Instance* inst = m_instances->instanceByFolderName(folder);
    if (!inst) {
        m_instanceTitle->setText(tr("No instance selected"));
        m_instanceInfo->clear();
        return;
    }
    m_instanceTitle->setText(inst->name());
    m_instanceInfo->setText(QStringLiteral("%1\nPlayed: %2")
                                .arg(inst->id(),
                                     inst->lastPlayed().isValid()
                                         ? inst->lastPlayed().toString(QStringLiteral("yyyy-MM-dd"))
                                         : tr("never")));
}

void MainWindow::applySearch(const QString&) { updateView(); }

// ------------------------------------------------------------- actions ----
void MainWindow::addInstance() {
    NewInstanceDialog dialog(m_instances, this);
    dialog.exec();
    updateView();
}

void MainWindow::viewFolders() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(Paths::root()));
}

void MainWindow::openSettings() {
    SettingsDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted) {
        Settings* global = Minecraft::AppSettings();
        Net::NetJob::setForcedOffline(
            global->getBool(QStringLiteral("network/forceOfflineMode")));
        m_offlineIndicator->setText(Net::NetJob::isForcedOffline() ? tr("Offline (forced)")
                                                                   : tr("Online"));
    }
}

void MainWindow::openHelp() {
    QMessageBox::information(
        this, tr("Help"),
        tr("%1 %2\n\nAn open-source launcher for Minecraft: Java Edition.\n\n"
           "Offline accounts work in singleplayer, LAN and servers with "
           "online-mode=false. Buying the game supports Mojang.")
            .arg(QString::fromUtf8(OPENBLOCK_APP_NAME), QString::fromUtf8(OPENBLOCK_VERSION)));
}

void MainWindow::manageAccounts() {
    Accounts::AccountStore& store = Accounts::AccountStore::instance();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Accounts"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QListWidget(&dialog);
    const std::function<void()> refreshList = [&dialog, &store, list]() {
        list->clear();
        for (const Accounts::Account& a : store.accounts()) {
            list->addItem(QStringLiteral("%1 (%2)").arg(
                a.name, a.type == Accounts::AccountType::Offline ? QObject::tr("offline")
                                                                 : QObject::tr("Microsoft")));
            list->item(list->count() - 1)->setData(Qt::UserRole, a.name);
        }
    };
    refreshList();
    layout->addWidget(list);
    auto* addOffline = new QPushButton(tr("Add offline account…"), &dialog);
    layout->addWidget(addOffline);
    auto* setDefault = new QPushButton(tr("Set as default"), &dialog);
    layout->addWidget(setDefault);
    auto* removeBtn = new QPushButton(tr("Remove"), &dialog);
    layout->addWidget(removeBtn);
    connect(addOffline, &QPushButton::clicked, &dialog, [&dialog, &store, refreshList, this] {
        bool ok = false;
        const QString name = QInputDialog::getText(
            &dialog, tr("Add offline account"),
            tr("Username (3-16 chars, letters, digits, underscore):"), QLineEdit::Normal, {},
            &ok);
        if (!ok || name.isEmpty()) return;
        QString err;
        const Accounts::Account account = Accounts::Account::offline(name, &err);
        if (!account.isValid()) {
            QMessageBox::warning(&dialog, tr("Add offline account"), err);
            return;
        }
        const bool first = store.isEmpty();
        if (!store.addAccount(account, &err) || !store.save(&err)) {
            QMessageBox::warning(&dialog, tr("Add offline account"), err);
            return;
        }
        if (first) {
            // First-run notice: what offline accounts can and cannot do.
            QMessageBox::information(
                &dialog, tr("Offline accounts"),
                tr("Offline accounts only work in singleplayer, LAN and servers with "
                   "online-mode=false.\nBuying the game supports Mojang."));
        }
        refreshList();
        refreshAccounts();
    });
    connect(setDefault, &QPushButton::clicked, &dialog, [&store, list] {
        const QListWidgetItem* item = list->currentItem();
        if (!item) return;
        store.setDefaultAccount(item->data(Qt::UserRole).toString());
        store.save();
    });
    connect(removeBtn, &QPushButton::clicked, &dialog, [&]() {
        QListWidgetItem* item = list->currentItem();
        if (!item) return;
        QString err;
        store.removeAccount(item->data(Qt::UserRole).toString(), &err);
        store.save(&err);
        refreshList();
    });
    dialog.exec();
}

void MainWindow::refreshAccounts() {
    m_accountBox->clear();
    const Accounts::Account def = Accounts::AccountStore::instance().defaultAccount();
    int defIdx = -1;
    const QList<Accounts::Account> accounts = Accounts::AccountStore::instance().accounts();
    for (int i = 0; i < accounts.size(); ++i) {
        m_accountBox->addItem(accounts[i].name);
        if (accounts[i].name == def.name) defIdx = i;
    }
    if (defIdx >= 0) m_accountBox->setCurrentIndex(defIdx);
}

void MainWindow::switchAccount(int index) {
    const QString name = m_accountBox->itemText(index);
    if (!name.isEmpty()) {
        Accounts::AccountStore::instance().setDefaultAccount(name);
        Accounts::AccountStore::instance().save();
    }
}

void MainWindow::startLaunch(Instance* instance, const Accounts::Account& account, bool demo) {
    if (!instance || !account.isValid()) {
        QMessageBox::warning(this, tr("Launch"),
                             tr("Select an instance and add an account first "
                                "(toolbar → Manage)."));
        return;
    }
    if (m_runningLaunch && m_runningLaunch->isGameRunning()) {
        QMessageBox::warning(this, tr("Launch"), tr("A game is already running."));
        return;
    }

    Launch::LaunchTask::Options options;
    options.session.username = account.name;
    options.session.uuid = account.uuid;
    options.session.accessToken = account.accessToken;
    options.session.userType = account.userType;
    options.session.valid = true;
    options.demoMode = demo;
    options.offlineMode = Net::NetJob::isForcedOffline();

    // No QObject parent: the TaskManager owns the task via TaskPtr.
    auto* task = new Launch::LaunchTask(*instance, options, nullptr);
    m_runningLaunch = task;
    m_console->attachLaunch(task);
    m_console->show();
    m_console->raise();
    connect(task, &Task::finished, this, &MainWindow::onLaunchFinished);
    TaskManager::instance().addTask(TaskPtr(task), tr("Launch %1").arg(instance->name()));
}

void MainWindow::launchSelected(bool demo) {
    const QString folder = selectedFolderName();
    Instance* inst = m_instances->instanceByFolderName(folder);
    Accounts::Account account;
    for (const Accounts::Account& a : Accounts::AccountStore::instance().accounts()) {
        if (a.name == m_accountBox->currentText()) account = a;
    }
    startLaunch(inst, account, demo);
}

void MainWindow::killSelected() {
    if (m_runningLaunch) m_runningLaunch->killGame();
}

void MainWindow::onLaunchFinished(bool) { updateView(); }

void MainWindow::editSelected() {
    const QString folder = selectedFolderName();
    Instance* inst = m_instances->instanceByFolderName(folder);
    if (!inst) return;
    InstanceWindow editor(inst, this);
    editor.exec();
    updateView();
}

void MainWindow::copySelected() {
    const QString folder = selectedFolderName();
    if (folder.isEmpty()) return;
    bool ok = false;
    const QString newName = QInputDialog::getText(this, tr("Copy instance"),
                                                  tr("New folder name:"), QLineEdit::Normal,
                                                  folder + QStringLiteral("-copy"), &ok);
    if (!ok || newName.isEmpty()) return;
    QString err;
    if (!m_instances->duplicate(folder, newName, &err)) {
        QMessageBox::warning(this, tr("Copy instance"), err);
        return;
    }
    updateView();
}

void MainWindow::deleteSelected() {
    const QString folder = selectedFolderName();
    if (folder.isEmpty()) return;
    const auto answer =
        QMessageBox::question(this, tr("Delete instance"),
                              tr("Move the instance \"%1\" to the trash?").arg(folder),
                              QMessageBox::Yes | QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) return;
    QString err;
    if (!m_instances->remove(folder, &err)) {
        QMessageBox::warning(this, tr("Delete instance"), err);
        return;
    }
    updateView();
}

void MainWindow::exportSelected() {
    // Native air-gap bundle (full instance zip); Modrinth/CF formats come with M9.
    const QString folder = selectedFolderName();
    if (folder.isEmpty()) return;
    const QString target = QFileDialog::getSaveFileName(
        this, tr("Export instance (native bundle)"),
        QDir::homePath() + u'/' + folder + QStringLiteral(".zip"));
    if (target.isEmpty()) return;
    QString err;
    if (!FS::createZipFromDir(Paths::instanceDir(folder), target, &err, folder)) {
        QMessageBox::warning(this, tr("Export instance"), err);
        return;
    }
    QMessageBox::information(this, tr("Export instance"), tr("Exported to %1").arg(target));
}

void MainWindow::changeGroupSelected() {
    const QString folder = selectedFolderName();
    if (folder.isEmpty()) return;
    const QStringList groups = m_instances->groups();
    bool ok = false;
    const QString group =
        QInputDialog::getItem(this, tr("Change group"), tr("Group (empty = none):"), groups,
                              0, true, &ok);
    if (!ok) return;
    m_instances->setGroup(folder, group);
    updateView();
}

void MainWindow::createShortcutSelected() {
    const QString folder = selectedFolderName();
    if (folder.isEmpty()) return;
    const QString exe = QCoreApplication::applicationFilePath();
#ifdef Q_OS_LINUX
    const QString desktopDir = QDir::homePath() + QStringLiteral("/Desktop");
    if (FS::ensureDirectoryExists(desktopDir)) {
        const QString desktopFile = desktopDir + u'/' + folder + QStringLiteral(".desktop");
        const QString content =
            QStringLiteral("[Desktop Entry]\nType=Application\nName=%1 (%2)\n"
                           "Exec=\"%3\" --launch %4 --dir %5\n")
                .arg(folder, QString::fromUtf8(OPENBLOCK_APP_NAME), exe, folder, Paths::root());
        FS::atomicWrite(desktopFile, content.toUtf8());
        QFile::setPermissions(desktopFile,
                              QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                  QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                                  QFileDevice::ExeGroup | QFileDevice::ReadOther |
                                  QFileDevice::ExeOther);
        QMessageBox::information(this, tr("Create shortcut"),
                                 tr("Shortcut created on the Desktop: %1").arg(desktopFile));
        return;
    }
#endif
    QMessageBox::information(this, tr("Create shortcut"),
                             tr("Launch this instance from the command line with:\n%1 --launch %2")
                                 .arg(exe, folder));
}

void MainWindow::openInstanceFolder() {
    const QString folder = selectedFolderName();
    if (!folder.isEmpty()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(Paths::instanceDir(folder)));
    }
}

void MainWindow::setStartupActions(const QString& launchInstance, const QString& profile,
                                   const QString& importFile, bool offlineMode) {
    QTimer::singleShot(200, this, [this, launchInstance, profile, importFile, offlineMode] {
        if (offlineMode) {
            Net::NetJob::setForcedOffline(true);
            m_offlineIndicator->setText(tr("Offline (forced)"));
        }
        if (!importFile.isEmpty()) {
            OBLOG_INFO("cli", QStringLiteral("CLI import requested: %1").arg(importFile));
            // Pack importers arrive with M9.
        }
        if (!launchInstance.isEmpty()) {
            Instance* inst = m_instances->instanceByFolderName(launchInstance);
            if (!inst) {
                QMessageBox::warning(this, tr("Launch"),
                                     tr("Instance not found: %1").arg(launchInstance));
                return;
            }
            Accounts::Account account = Accounts::AccountStore::instance().defaultAccount();
            if (!profile.isEmpty()) {
                for (const Accounts::Account& a : Accounts::AccountStore::instance().accounts()) {
                    if (a.name == profile) account = a;
                }
            }
            if (!account.isValid()) {
                bool ok = false;
                const QString name = QInputDialog::getText(
                    this, tr("Offline account"), tr("Username:"), QLineEdit::Normal, {}, &ok);
                if (!ok) return;
                QString err;
                account = Accounts::Account::offline(name, &err);
                if (!account.isValid() || !Accounts::AccountStore::instance().addAccount(account, &err) ||
                    !Accounts::AccountStore::instance().save(&err)) {
                    QMessageBox::warning(this, tr("Offline account"), err);
                    return;
                }
                refreshAccounts();
            }
            startLaunch(inst, account, false);
        }
    });
}

}  // namespace OpenBlock
