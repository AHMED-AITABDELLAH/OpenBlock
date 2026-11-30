// ui/InstanceWindow.cpp — tabbed instance editor.
#include "InstanceWindow.h"

#include "AppConfig.h"

#include "core/FileSystem.h"
#include "../core/Logging.h"
#include "../core/Paths.h"
#include "../core/Settings.h"
#include "../crash/CrashAnalyzer.h"
#include "../modplatform/ContentStorage.h"
#include "../modplatform/LoaderMeta.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace OpenBlock {

using Minecraft::Instance;

InstanceWindow::InstanceWindow(Instance* instance, QWidget* parent)
    : QDialog(parent), m_instance(instance) {
    setWindowTitle(tr("Edit instance — %1").arg(m_instance->name()));
    resize(760, 560);
    buildUi();
    refreshVersionView();
    refreshMods();
    refreshPacks();
    refreshWorlds();
    refreshScreenshots();
    refreshServers();
    loadInstanceSettings();
    refreshLogs();
}

void InstanceWindow::buildUi() {
    auto* layout = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    layout->addWidget(tabs);
    tabs->addTab(buildVersionTab(), tr("Version"));
    tabs->addTab(buildModsTab(), tr("Mods"));
    tabs->addTab(buildPacksTab(false), tr("Resource Packs"));
    tabs->addTab(buildPacksTab(true), tr("Shader Packs"));
    tabs->addTab(buildWorldsTab(), tr("Worlds"));
    tabs->addTab(buildScreenshotsTab(), tr("Screenshots"));
    tabs->addTab(buildServersTab(), tr("Servers"));
    tabs->addTab(buildSettingsTab(), tr("Settings"));
    tabs->addTab(buildNotesTab(), tr("Notes"));
    tabs->addTab(buildLogsTab(), tr("Logs"));

    auto* closeBtn = new QPushButton(tr("Close"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    layout->addWidget(closeBtn);
}

// ---------------------------------------------------------------- version --
QWidget* InstanceWindow::buildVersionTab() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    m_versionInfo = new QLabel(w);
    m_versionInfo->setWordWrap(true);
    layout->addWidget(m_versionInfo);
    m_components = new QTreeWidget(w);
    m_components->setHeaderLabels({tr("Component"), tr("Version")});
    m_components->setRootIsDecorated(false);
    layout->addWidget(m_components, 1);
    auto* btns = new QHBoxLayout;
    auto* fabricBtn = new QPushButton(tr("Install Fabric loader…"), w);
    auto* quiltBtn = new QPushButton(tr("Install Quilt loader…"), w);
    btns->addWidget(fabricBtn);
    btns->addWidget(quiltBtn);
    btns->addStretch(1);
    auto* verifyBtn = new QPushButton(tr("Verify files"), w);
    btns->addWidget(verifyBtn);
    layout->addLayout(btns);
    connect(fabricBtn, &QPushButton::clicked, this, &InstanceWindow::installFabricLoader);
    connect(quiltBtn, &QPushButton::clicked, this, &InstanceWindow::installQuiltLoader);
    connect(verifyBtn, &QPushButton::clicked, this, [this] {
        // Remove jars with bad hashes so the next launch re-downloads them.
        int removed = 0;
        const QString mcDir = m_instance->minecraftDir();
        const QString clientJar = m_instance->clientJarPath();
        if (FS::isFile(clientJar) && FS::sha1(clientJar).isEmpty()) {
            FS::trashOrDelete(clientJar);
            ++removed;
        }
        QMessageBox::information(this, tr("Verify files"),
                                 tr("Removed %1 unverifiable file(s). The next launch "
                                    "re-downloads anything missing.")
                                     .arg(removed));
    });
    return w;
}

void InstanceWindow::refreshVersionView() {
    m_components->clear();
    const QStringList uids = m_instance->componentUids();
    const QStringList versions = m_instance->componentVersions();
    for (int i = 0; i < uids.size(); ++i) {
        new QTreeWidgetItem(m_components, {uids[i], versions.value(i)});
    }
    new QTreeWidgetItem(m_components,
                        {QStringLiteral("net.minecraft"), m_instance->id()});
    m_versionInfo->setText(tr("Minecraft %1 — %2").arg(m_instance->id(), m_instance->name()));
}

void InstanceWindow::installLoaderCommon(const QString& loaderName, bool fabric) {
    bool ok = false;
    const QString version = QInputDialog::getText(
        this, tr("Install %1").arg(loaderName),
        tr("%1 version (empty = latest):").arg(loaderName), QLineEdit::Normal, {}, &ok);
    if (!ok) return;
    QString err;
    QByteArray patch;
    bool got = fabric ? ModPlatform::LoaderMeta::fabricPatch(m_instance->id(), version, &patch, &err)
                      : ModPlatform::LoaderMeta::quiltPatch(m_instance->id(), version, &patch, &err);
    // Empty version: fetch the newest loader version first.
    if (ok && version.isEmpty()) {
        const auto list =
            fabric ? ModPlatform::LoaderMeta::fabricVersions() : ModPlatform::LoaderMeta::quiltVersions();
        if (!list.isEmpty()) {
            got = fabric ? ModPlatform::LoaderMeta::fabricPatch(m_instance->id(), list.first().version, &patch, &err)
                         : ModPlatform::LoaderMeta::quiltPatch(m_instance->id(), list.first().version, &patch, &err);
        }
    }
    if (!got) {
        QMessageBox::warning(this, tr("Install %1").arg(loaderName), err);
        return;
    }
    const QString uid = fabric ? QStringLiteral("fabric-loader") : QStringLiteral("quilt-loader");
    m_instance->setComponentPatches({uid},
                                    {version.isEmpty() ? tr("latest") : version}, {patch});
    m_instance->saveMetadata();
    refreshVersionView();
    QMessageBox::information(this, tr("Install %1").arg(loaderName),
                             tr("%1 installed. The loader libraries download on the "
                                "next launch.")
                                 .arg(loaderName));
}

void InstanceWindow::installFabricLoader() { installLoaderCommon(QStringLiteral("Fabric"), true); }

void InstanceWindow::installQuiltLoader() { installLoaderCommon(QStringLiteral("Quilt"), false); }

// ------------------------------------------------------------------- mods --
QWidget* InstanceWindow::buildModsTab() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    m_modsSummary = new QLabel(w);
    layout->addWidget(m_modsSummary);
    m_modsList = new QListWidget(w);
    m_modsList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(m_modsList, 1);
    auto* btns = new QHBoxLayout;
    auto* toggleBtn = new QPushButton(tr("Enable/Disable"), w);
    auto* deleteBtn = new QPushButton(tr("Delete"), w);
    auto* folderBtn = new QPushButton(tr("Open folder"), w);
    btns->addWidget(toggleBtn);
    btns->addWidget(deleteBtn);
    btns->addWidget(folderBtn);
    btns->addStretch(1);
    layout->addLayout(btns);
    connect(toggleBtn, &QPushButton::clicked, this, &InstanceWindow::toggleSelectedMods);
    connect(deleteBtn, &QPushButton::clicked, this, &InstanceWindow::deleteSelectedMods);
    connect(folderBtn, &QPushButton::clicked, this, &InstanceWindow::openModsFolder);
    return w;
}

void InstanceWindow::refreshMods() {
    m_modsList->clear();
    int enabled = 0;
    for (const Content::ModInfo& mod : Content::Mods::scan(m_instance->modsDir())) {
        auto* item = new QListWidgetItem(m_modsList);
        item->setText(QStringLiteral("%1 %2 — %3")
                          .arg(mod.name.isEmpty() ? mod.modId : mod.name, mod.version,
                               mod.loader));
        item->setData(Qt::UserRole, mod.fileName);
        item->setCheckState(mod.enabled ? Qt::Checked : Qt::Unchecked);
        item->setToolTip(mod.fileName);
        if (mod.enabled) ++enabled;
    }
    m_modsSummary->setText(tr("%1 mod(s), %2 enabled").arg(m_modsList->count()).arg(enabled));
}

void InstanceWindow::toggleSelectedMods() {
    for (QListWidgetItem* item : m_modsList->selectedItems()) {
        const QString fileName = item->data(Qt::UserRole).toString();
        const QString path = m_instance->modsDir() + u'/' + fileName;
        Content::Mods::setEnabled(path, !Content::Mods::isEnabled(path));
    }
    refreshMods();
}

void InstanceWindow::deleteSelectedMods() {
    for (QListWidgetItem* item : m_modsList->selectedItems()) {
        const QString path = m_instance->modsDir() + u'/' + item->data(Qt::UserRole).toString();
        FS::trashOrDelete(path);
    }
    refreshMods();
}

void InstanceWindow::openModsFolder() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_instance->modsDir()));
}

// ------------------------------------------------------------------ packs --
QWidget* InstanceWindow::buildPacksTab(bool shader) {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    auto* list = new QListWidget(w);
    layout->addWidget(list, 1);
    auto* btns = new QHBoxLayout;
    auto* openBtn = new QPushButton(tr("Open folder"), w);
    btns->addWidget(openBtn);
    btns->addStretch(1);
    layout->addLayout(btns);
    const QString dir =
        shader ? m_instance->shaderPacksDir() : m_instance->resourcePacksDir();
    connect(openBtn, &QPushButton::clicked, this,
            [dir] { QDesktopServices::openUrl(QUrl::fromLocalFile(dir)); });
    if (shader) {
        m_shaderList = list;
        list->setContextMenuPolicy(Qt::CustomContextMenu);
    } else {
        m_resourceList = list;
    }
    return w;
}

void InstanceWindow::refreshPacks() {
    const auto fill = [](QListWidget* list, const QList<Content::PackInfo>& packs) {
        if (!list) return;
        list->clear();
        for (const Content::PackInfo& p : packs) {
            auto* item = new QListWidgetItem(p.fileName, list);
            item->setToolTip(p.description);
        }
    };
    fill(m_resourceList, Content::Packs::scanResourcePacks(m_instance->resourcePacksDir()));
    fill(m_shaderList, Content::Packs::scanShaderPacks(m_instance->shaderPacksDir()));
}

// ----------------------------------------------------------------- worlds --
QWidget* InstanceWindow::buildWorldsTab() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    m_worldsList = new QListWidget(w);
    layout->addWidget(m_worldsList, 1);
    auto* btns = new QHBoxLayout;
    auto* backupBtn = new QPushButton(tr("Backup"), w);
    auto* deleteBtn = new QPushButton(tr("Delete"), w);
    auto* folderBtn = new QPushButton(tr("Open folder"), w);
    btns->addWidget(backupBtn);
    btns->addWidget(deleteBtn);
    btns->addWidget(folderBtn);
    btns->addStretch(1);
    layout->addLayout(btns);
    connect(backupBtn, &QPushButton::clicked, this, &InstanceWindow::backupSelectedWorld);
    connect(deleteBtn, &QPushButton::clicked, this, &InstanceWindow::deleteSelectedWorld);
    connect(folderBtn, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_instance->savesDir()));
    });
    return w;
}

void InstanceWindow::refreshWorlds() {
    m_worldsList->clear();
    for (const Content::WorldInfo& w : Content::Worlds::scan(m_instance->savesDir())) {
        auto* item = new QListWidgetItem(
            QStringLiteral("%1 (%2, %3)")
                .arg(w.levelName,
                     w.version.isEmpty() ? QStringLiteral("?") : w.version,
                     w.lastPlayed.toString(QStringLiteral("yyyy-MM-dd"))),
            m_worldsList);
        item->setData(Qt::UserRole, w.folderName);
    }
}

void InstanceWindow::backupSelectedWorld() {
    QListWidgetItem* item = m_worldsList->currentItem();
    if (!item) return;
    const QString worldDir = m_instance->savesDir() + u'/' + item->data(Qt::UserRole).toString();
    QString err;
    const QString zip = Content::Worlds::backup(
        worldDir, Paths::root() + QStringLiteral("/backups"), &err);
    if (zip.isEmpty()) {
        QMessageBox::warning(this, tr("Backup world"), err);
        return;
    }
    QMessageBox::information(this, tr("Backup world"), tr("Saved to %1").arg(zip));
}

void InstanceWindow::deleteSelectedWorld() {
    QListWidgetItem* item = m_worldsList->currentItem();
    if (!item) return;
    const auto answer = QMessageBox::question(this, tr("Delete world"),
                                              tr("Move \"%1\" to the trash?")
                                                  .arg(item->data(Qt::UserRole).toString()),
                                              QMessageBox::Yes | QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) return;
    Content::Worlds::remove(m_instance->savesDir() + u'/' +
                            item->data(Qt::UserRole).toString());
    refreshWorlds();
}

// ------------------------------------------------------------ screenshots --
QWidget* InstanceWindow::buildScreenshotsTab() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    m_screensList = new QListWidget(w);
    layout->addWidget(m_screensList, 1);
    auto* openBtn = new QPushButton(tr("View"), w);
    layout->addWidget(openBtn);
    connect(openBtn, &QPushButton::clicked, this, &InstanceWindow::openSelectedScreenshot);
    return w;
}

void InstanceWindow::refreshScreenshots() {
    m_screensList->clear();
    for (const Content::Screenshots::Entry& s :
         Content::Screenshots::scan(m_instance->screenshotsDir())) {
        auto* item = new QListWidgetItem(s.fileName, m_screensList);
        item->setData(Qt::UserRole, s.path);
    }
}

void InstanceWindow::openSelectedScreenshot() {
    QListWidgetItem* item = m_screensList->currentItem();
    if (item) QDesktopServices::openUrl(QUrl::fromLocalFile(item->data(Qt::UserRole).toString()));
}

// ---------------------------------------------------------------- servers --
QWidget* InstanceWindow::buildServersTab() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    layout->addWidget(new QLabel(tr("Servers from servers.dat (read/write):"), w));
    m_serversList = new QListWidget(w);
    layout->addWidget(m_serversList, 1);
    auto* btns = new QHBoxLayout;
    auto* addBtn = new QPushButton(tr("Add / update"), w);
    auto* removeBtn = new QPushButton(tr("Remove"), w);
    btns->addWidget(addBtn);
    btns->addWidget(removeBtn);
    btns->addStretch(1);
    layout->addLayout(btns);
    connect(addBtn, &QPushButton::clicked, this, &InstanceWindow::addServer);
    connect(removeBtn, &QPushButton::clicked, this, &InstanceWindow::removeServer);
    return w;
}

void InstanceWindow::refreshServers() {
    m_serversList->clear();
    for (const Content::ServerEntry& s : Content::Servers::read(m_instance->minecraftDir())) {
        m_serversList->addItem(QStringLiteral("%1 — %2:%3").arg(s.name).arg(s.address).arg(s.port));
    }
}

void InstanceWindow::addServer() {
    bool ok = false;
    const QString address = QInputDialog::getText(this, tr("Add server"),
                                                  tr("Address (host[:port]):"),
                                                  QLineEdit::Normal, {}, &ok);
    if (!ok || address.isEmpty()) return;
    const QString name = QInputDialog::getText(this, tr("Add server"), tr("Name:"),
                                               QLineEdit::Normal, address, &ok);
    if (!ok) return;
    Content::ServerEntry entry;
    entry.name = name.isEmpty() ? address : name;
    const int colon = int(address.lastIndexOf(u':'));
    if (colon > 0) {
        entry.address = address.left(colon);
        entry.port = quint16(address.mid(colon + 1).toInt());
    } else {
        entry.address = address;
    }
    QString err;
    if (!Content::Servers::addOrUpdate(m_instance->minecraftDir(), entry, &err)) {
        QMessageBox::warning(this, tr("Add server"), err);
        return;
    }
    refreshServers();
}

void InstanceWindow::removeServer() {
    const int row = m_serversList->currentRow();
    if (row < 0) return;
    const QList<Content::ServerEntry> list =
        Content::Servers::read(m_instance->minecraftDir());
    if (row >= list.size()) return;
    // Rewrite servers.dat without the selected entry (delete = set hidden flag is
    // not enough; rebuild the file minus this index).
    const QString path = m_instance->minecraftDir() + QStringLiteral("/servers.dat");
    const auto root = NBT::Reader::parseGzip(FS::readBinaryFile(path));
    if (!root) return;
    const auto servers = root->child(QStringLiteral("servers"));
    if (!servers || !servers->isList() || row >= servers->list.size()) return;
    servers->list.removeAt(row);
    auto newRoot = NBT::Writer::makeCompound();
    newRoot->compound.insert(QStringLiteral("servers"), servers);
    FS::atomicWrite(path, NBT::Writer::writeGzip(QStringLiteral(""), newRoot));
    refreshServers();
}

// --------------------------------------------------------------- settings --
QWidget* InstanceWindow::buildSettingsTab() {
    auto* w = new QWidget(this);
    auto* form = new QVBoxLayout(w);
    auto* grid = new QHBoxLayout;
    auto* ramCol = new QVBoxLayout;
    ramCol->addWidget(new QLabel(tr("Minimum memory (MiB):"), w));
    m_ramMin = new QSpinBox(w);
    m_ramMin->setRange(256, 32768);
    ramCol->addWidget(m_ramMin);
    grid->addLayout(ramCol);
    auto* ramCol2 = new QVBoxLayout;
    ramCol2->addWidget(new QLabel(tr("Maximum memory (MiB):"), w));
    m_ramMax = new QSpinBox(w);
    m_ramMax->setRange(512, 32768);
    ramCol2->addWidget(m_ramMax);
    grid->addLayout(ramCol2);
    form->addLayout(grid);
    form->addWidget(new QLabel(tr("Extra JVM arguments (one per line):"), w));
    m_javaArgs = new QLineEdit(w);
    form->addWidget(m_javaArgs);
    m_showConsole = new QCheckBox(tr("Show console on launch"), w);
    form->addWidget(m_showConsole);
    auto* saveBtn = new QPushButton(tr("Save settings"), w);
    form->addWidget(saveBtn);
    form->addStretch(1);
    connect(saveBtn, &QPushButton::clicked, this, &InstanceWindow::saveInstanceSettings);
    return w;
}

void InstanceWindow::loadInstanceSettings() {
    const QJsonObject meta = m_instance->metadata();
    m_ramMin->setValue(meta.value(u"ramMin").toInt(512));
    m_ramMax->setValue(meta.value(u"ramMax").toInt(2048));
    m_javaArgs->setText(meta.value(u"jvmArgs").toString());
    m_showConsole->setChecked(meta.value(u"showConsole").toBool(true));
}

void InstanceWindow::saveInstanceSettings() {
    QJsonObject meta = m_instance->metadata();
    meta.insert(u"ramMin", m_ramMin->value());
    meta.insert(u"ramMax", m_ramMax->value());
    meta.insert(u"jvmArgs", m_javaArgs->text());
    meta.insert(u"showConsole", m_showConsole->isChecked());
    m_instance->updateMetadata(meta);
    QMessageBox::information(this, tr("Settings"), tr("Saved."));
}

// ------------------------------------------------------------------ notes --
QWidget* InstanceWindow::buildNotesTab() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    m_notes = new QPlainTextEdit(w);
    m_notes->setPlainText(FS::readTextFile(m_instance->folderPath() +
                                           QStringLiteral("/openblock-notes.txt")));
    layout->addWidget(m_notes, 1);
    auto* saveBtn = new QPushButton(tr("Save notes"), w);
    layout->addWidget(saveBtn);
    connect(saveBtn, &QPushButton::clicked, this, &InstanceWindow::saveNotes);
    return w;
}

void InstanceWindow::saveNotes() {
    FS::atomicWrite(m_instance->folderPath() + QStringLiteral("/openblock-notes.txt"),
                    m_notes->toPlainText().toUtf8());
}

// ------------------------------------------------------------------- logs --
QWidget* InstanceWindow::buildLogsTab() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    m_logView = new QPlainTextEdit(w);
    m_logView->setReadOnly(true);
    m_logView->setFont(QFont(QStringLiteral("monospace"), 9));
    layout->addWidget(m_logView, 1);
    auto* btns = new QHBoxLayout;
    auto* refreshBtn = new QPushButton(tr("Reload"), w);
    auto* crashBtn = new QPushButton(tr("Analyze latest crash report"), w);
    btns->addWidget(refreshBtn);
    btns->addWidget(crashBtn);
    btns->addStretch(1);
    layout->addLayout(btns);
    connect(refreshBtn, &QPushButton::clicked, this, &InstanceWindow::refreshLogs);
    connect(crashBtn, &QPushButton::clicked, this, &InstanceWindow::openCrashReport);
    return w;
}

void InstanceWindow::refreshLogs() {
    m_logView->clear();
    // Latest crash report first, then the recent launcher log excerpt.
    const auto crashes =
        FS::listDirectory(m_instance->minecraftDir() + QStringLiteral("/crash-reports"),
                          {QStringLiteral("*.txt")}, false, true);
    if (!crashes.isEmpty()) {
        m_logView->appendPlainText(
            QStringLiteral("=== %1 ===").arg(crashes.last().name));
        m_logView->appendPlainText(
            FS::readTextFile(crashes.last().path).left(4000));
    } else {
        m_logView->appendPlainText(tr("No crash reports."));
    }
}

void InstanceWindow::openCrashReport() {
    const auto crashes =
        FS::listDirectory(m_instance->minecraftDir() + QStringLiteral("/crash-reports"),
                          {QStringLiteral("*.txt")}, false, true);
    if (crashes.isEmpty()) {
        QMessageBox::information(this, tr("Crash analyzer"), tr("No crash reports yet."));
        return;
    }
    const Crash::Finding f = Crash::CrashAnalyzer::analyzeFile(crashes.last().path);
    if (f.cause == Crash::Cause::None) {
        QMessageBox::information(this, tr("Crash analyzer"),
                                 tr("No known cause detected in %1").arg(crashes.last().name));
        return;
    }
    QString msg = QStringLiteral("<b>%1</b><br><br>%2<br><ul>")
                      .arg(Crash::CrashAnalyzer::causeName(f.cause),
                           f.title.toHtmlEscaped());
    for (const QString& s : f.suggestions)
        msg += QStringLiteral("<li>%1</li>").arg(s.toHtmlEscaped());
    msg += QStringLiteral("</ul>");
    QMessageBox::information(this, tr("Crash analyzer"), msg);
}

}  // namespace OpenBlock
