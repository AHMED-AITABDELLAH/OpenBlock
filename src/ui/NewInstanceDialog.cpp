// ui/NewInstanceDialog.cpp
#include "NewInstanceDialog.h"

#include "AppConfig.h"

#include "core/FileSystem.h"
#include "core/Paths.h"
#include "minecraft/Manifest.h"
#include "modplatform/ModrinthAPI.h"
#include "modplatform/PackImport.h"
#include "net/Net.h"

#include <QComboBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QRegularExpression>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace OpenBlock {

NewInstanceDialog::NewInstanceDialog(Minecraft::InstanceList* instances, QWidget* parent)
    : QDialog(parent), m_instances(instances) {
    setWindowTitle(tr("Add instance"));
    resize(780, 520);

    auto* layout = new QHBoxLayout(this);

    // Sidebar
    auto* sidebar = new QListWidget(this);
    sidebar->setFixedWidth(170);
    sidebar->addItem(tr("Custom version"));
    sidebar->addItem(tr("Import a pack"));
    sidebar->addItem(tr("Modrinth"));
    sidebar->addItem(tr("Technic"));
    layout->addWidget(sidebar);

    auto* stack = new QStackedWidget(this);
    stack->addWidget(buildCustomPage());
    stack->addWidget(buildImportPage());
    stack->addWidget(buildModrinthPage());
    stack->addWidget(buildTechnicPage());
    layout->addWidget(stack, 1);

    connect(sidebar, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    sidebar->setCurrentRow(0);
}

QWidget* NewInstanceDialog::buildCustomPage() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    layout->addWidget(new QLabel(tr("Minecraft version:"), w));
    m_versionBox = new QComboBox(w);
    const auto versions = Minecraft::MojangManifest::load(!Net::NetJob::isForcedOffline());
    for (const auto& v : versions) {
        if (v.type == QStringLiteral("release")) m_versionBox->addItem(v.id);
    }
    layout->addWidget(m_versionBox);
    layout->addWidget(new QLabel(tr("Instance name (optional):"), w));
    m_nameEdit = new QLineEdit(w);
    m_nameEdit->setPlaceholderText(m_versionBox->currentText());
    layout->addWidget(m_nameEdit);
    layout->addStretch(1);
    auto* okBtn = new QPushButton(tr("Create"), w);
    layout->addWidget(okBtn);
    connect(okBtn, &QPushButton::clicked, this, &NewInstanceDialog::createCustom);
    return w;
}

void NewInstanceDialog::createCustom() {
    const QString versionId = m_versionBox->currentText();
    if (versionId.isEmpty()) return;
    const QString name =
        m_nameEdit->text().isEmpty() ? versionId : m_nameEdit->text();
    QString err;
    Minecraft::Instance* created = m_instances->create(
        versionId + QStringLiteral("-") +
            QString::number(QDateTime::currentSecsSinceEpoch() % 100000),
        versionId, name, &err);
    if (!created) {
        QMessageBox::warning(this, tr("Add instance"), err);
        return;
    }
    // Cache the version JSON for the chosen version (small fetch).
    auto* job = new Net::NetJob(QStringLiteral("Download %1 version JSON").arg(versionId), 1);
    Net::RequestSpec spec;
    spec.url = QUrl(Minecraft::MojangManifest::versionUrl(versionId));
    spec.destPath =
        Paths::metaCacheDir() + QStringLiteral("/versions/") + versionId + QStringLiteral(".json");
    spec.cacheMode = Net::CacheMode::Default;
    job->addRequest(spec);
    TaskManager::instance().addTask(TaskPtr(job), tr("Download %1").arg(versionId));
    accept();
}

QWidget* NewInstanceDialog::buildImportPage() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    layout->addWidget(new QLabel(
        tr("Import a modpack: Modrinth (.mrpack), CurseForge (manifest.zip), "
           "MultiMC/Prism (mmc-pack.zip), Technic (pack.zip) or a native bundle."),
        w));
    auto* row = new QHBoxLayout;
    m_importPath = new QLineEdit(w);
    m_importPath->setPlaceholderText(tr("Path to zip…"));
    row->addWidget(m_importPath, 1);
    auto* browse = new QPushButton(tr("Browse…"), w);
    row->addWidget(browse);
    layout->addLayout(row);
    auto* okBtn = new QPushButton(tr("Import"), w);
    layout->addWidget(okBtn);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(
            this, tr("Import pack"), QDir::homePath(),
            tr("Modpacks (*.mrpack *.zip)"));
        if (!path.isEmpty()) m_importPath->setText(path);
    });
    connect(okBtn, &QPushButton::clicked, this, &NewInstanceDialog::importPack);
    layout->addStretch(1);
    return w;
}

void NewInstanceDialog::importPack() {
    const QString path = m_importPath->text();
    if (path.isEmpty() || !FS::isFile(path)) {
        QMessageBox::warning(this, tr("Import"), tr("Pick a pack zip first."));
        return;
    }
    QString folder = FS::fileNameOf(path).section(QChar::fromLatin1(46), 0, 0).toLower();
    folder.replace(QRegularExpression(QStringLiteral("[^a-z0-9-]+")), QStringLiteral("-"));
    const auto result = ModPlatform::PackImport::importFromZip(
        path, folder + QStringLiteral("-") +
                  QString::number(QDateTime::currentSecsSinceEpoch() % 100000));
    if (!result.ok) {
        QMessageBox::warning(this, tr("Import"), result.error);
        return;
    }
    QString summary =
        tr("Imported \"%1\" (Minecraft %2").arg(result.displayName, result.mcVersion);
    if (!result.loaderDescription.isEmpty())
        summary += QStringLiteral(", %1").arg(result.loaderDescription);
    summary += u')';
    // Queue manifest-style downloads (Modrinth env-aware files).
    if (!result.pendingDownloads.isEmpty()) {
        auto* job = new Net::NetJob(QStringLiteral("Download pack files"), 4);
        const QString mcDir =
            Paths::instanceDir(result.folderName) + QStringLiteral("/minecraft");
        for (const auto& pd : result.pendingDownloads) {
            Net::RequestSpec spec;
            spec.url = QUrl(pd.url);
            spec.destPath = mcDir + u'/' + pd.destPath;
            spec.expectedHash = pd.sha1;
            spec.cacheMode = Net::CacheMode::NoCache;
            spec.maxRetries = 2;
            spec.timeoutMs = 120000;
            job->addRequest(spec);
        }
        TaskManager::instance().addTask(TaskPtr(job), tr("Pack files (%1)").arg(result.folderName));
        summary += tr(" — %1 file(s) downloading").arg(result.pendingDownloads.size());
    }
    for (const QString& warn : result.warnings)
        summary += QStringLiteral("\n\n") + warn;
    QMessageBox::information(this, tr("Import"), summary);
    accept();
}

QWidget* NewInstanceDialog::buildModrinthPage() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    auto* row = new QHBoxLayout;
    m_searchBox = new QLineEdit(w);
    m_searchBox->setPlaceholderText(tr("Search Modrinth modpacks…"));
    row->addWidget(m_searchBox, 1);
    auto* searchBtn = new QPushButton(tr("Search"), w);
    row->addWidget(searchBtn);
    layout->addLayout(row);
    m_results = new QListWidget(w);
    layout->addWidget(m_results, 1);
    m_modrinthStatus = new QLabel(w);
    m_modrinthStatus->setStyleSheet(QStringLiteral("color: #888;"));
    layout->addWidget(m_modrinthStatus);
    auto* installBtn = new QPushButton(tr("Download and import"), w);
    layout->addWidget(installBtn);
    connect(searchBtn, &QPushButton::clicked, this, &NewInstanceDialog::searchModrinth);
    connect(installBtn, &QPushButton::clicked, this,
            &NewInstanceDialog::installModrinthPack);
    return w;
}

void NewInstanceDialog::searchModrinth() {
    const QString query = m_searchBox->text();
    if (query.isEmpty()) return;
    m_results->clear();
    m_modrinthStatus->setText(tr("Searching…"));
    QString err;
    const auto results = ModPlatform::ModrinthAPI::search(
        query, {QStringLiteral("project_type:modpack")}, 20, &err);
    if (results.isEmpty()) {
        m_modrinthStatus->setText(err.isEmpty() ? tr("No results.") : err);
        return;
    }
    for (const auto& r : results) {
        auto* item = new QListWidgetItem(
            QStringLiteral("%1 — %2 downloads").arg(r.title).arg(r.downloads), m_results);
        item->setData(Qt::UserRole, r.projectId);
        item->setToolTip(r.description);
    }
    m_modrinthStatus->setText(tr("%1 result(s)").arg(results.size()));
}

void NewInstanceDialog::installModrinthPack() {
    QListWidgetItem* item = m_results->currentItem();
    if (!item) return;
    const QString projectId = item->data(Qt::UserRole).toString();
    m_modrinthStatus->setText(tr("Fetching versions…"));
    QString err;
    const auto versions =
        ModPlatform::ModrinthAPI::projectVersions(projectId, {}, {}, &err);
    if (versions.isEmpty()) {
        m_modrinthStatus->setText(err.isEmpty() ? tr("No versions.") : err);
        return;
    }
    // Download the newest pack file to the temp dir, then import it.
    const ModPlatform::ModrinthVersion v = versions.first();
    QString fileUrl, fileName;
    for (const auto& f : v.files) {
        if (f.primary || fileUrl.isEmpty()) {
            fileUrl = f.url;
            fileName = f.fileName;
        }
    }
    if (fileUrl.isEmpty()) {
        m_modrinthStatus->setText(tr("No downloadable file."));
        return;
    }
    const QString dest = Paths::tmpDir() + u'/' + fileName;
    Net::RequestSpec spec;
    spec.url = QUrl(fileUrl);
    spec.destPath = dest;
    spec.cacheMode = Net::CacheMode::NoCache;
    spec.maxRetries = 1;
    spec.timeoutMs = 180000;
    auto* job = new Net::NetJob(QStringLiteral("Download %1").arg(fileName), 1);
    job->addRequest(spec);
    m_modrinthStatus->setText(tr("Downloading %1…").arg(fileName));
    connect(job, &Task::finished, this, [this, dest, job](bool ok, const QString& reason) {
        if (!ok) {
            m_modrinthStatus->setText(reason);
            return;
        }
        const auto result = ModPlatform::PackImport::importFromZip(
            dest, FS::fileNameOf(dest).left(40).toLower());
        if (!result.ok) {
            m_modrinthStatus->setText(result.error);
            return;
        }
        // Queue env-aware pack downloads into the new instance.
        if (!result.pendingDownloads.isEmpty()) {
            auto* filesJob = new Net::NetJob(QStringLiteral("Download pack files"), 4);
            const QString mcDir = Paths::instanceDir(result.folderName) +
                                  QStringLiteral("/minecraft");
            for (const auto& pd : result.pendingDownloads) {
                Net::RequestSpec s;
                s.url = QUrl(pd.url);
                s.destPath = mcDir + u'/' + pd.destPath;
                s.expectedHash = pd.sha1;
                s.cacheMode = Net::CacheMode::NoCache;
                s.maxRetries = 2;
                s.timeoutMs = 120000;
                filesJob->addRequest(s);
            }
            TaskManager::instance().addTask(TaskPtr(filesJob),
                                            tr("Pack files (%1)").arg(result.folderName));
        }
        QMessageBox::information(
            this, tr("Modrinth"),
            tr("Imported \"%1\" (Minecraft %2)").arg(result.displayName, result.mcVersion));
        accept();
    });
    TaskManager::instance().addTask(TaskPtr(job), tr("Modrinth pack"));
}

QWidget* NewInstanceDialog::buildTechnicPage() {
    auto* w = new QWidget(this);
    auto* layout = new QVBoxLayout(w);
    layout->addWidget(new QLabel(
        tr("Import a Technic modpack from a pack.zip (download it from the "
           "Technic platform first — their search API is not public):"), w));
    auto* row = new QHBoxLayout;
    m_importPath = new QLineEdit(w);
    m_importPath->setPlaceholderText(tr("Path to pack zip…"));
    row->addWidget(m_importPath, 1);
    auto* browse = new QPushButton(tr("Browse…"), w);
    row->addWidget(browse);
    layout->addLayout(row);
    auto* okBtn = new QPushButton(tr("Import"), w);
    layout->addWidget(okBtn);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString path =
            QFileDialog::getOpenFileName(this, tr("Import pack"), QDir::homePath(),
                                         tr("Modpacks (*.zip)"));
        if (!path.isEmpty()) m_importPath->setText(path);
    });
    connect(okBtn, &QPushButton::clicked, this, &NewInstanceDialog::importTechnic);
    layout->addStretch(1);
    return w;
}

void NewInstanceDialog::importTechnic() { importPack(); }

}  // namespace OpenBlock
