// ui/FirstRunWizard.cpp
#include "FirstRunWizard.h"

#include "AppConfig.h"
#include "ThemeManager.h"

#include "accounts/Account.h"  // AccountStore is declared here too
#include "core/FileSystem.h"
#include "../core/Paths.h"
#include "../core/Settings.h"
#include "../minecraft/Manifest.h"
#include "../minecraft/Instance.h"
#include "../minecraft/InstanceList.h"
#include "../net/Net.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QRadioButton>
#include <QVBoxLayout>

namespace OpenBlock {

FirstRunWizard::FirstRunWizard(QWidget* parent) : QWizard(parent) {
    setWindowTitle(tr("Welcome to %1").arg(QStringLiteral(OPENBLOCK_APP_NAME)));
    setWizardStyle(QWizard::ModernStyle);
    resize(560, 420);

    // ---- Page 1: language ----
    QWizardPage* langPage = new QWizardPage;
    langPage->setTitle(tr("Language / Langue / اللغة / Idioma"));
    auto* langLayout = new QVBoxLayout(langPage);
    auto* langBox = new QComboBox(langPage);
    langBox->addItems({QStringLiteral("English"), QStringLiteral("Français"),
                       QStringLiteral("العربية"), QStringLiteral("Español")});
    langLayout->addWidget(new QLabel(tr("Choose your language:"), langPage));
    langLayout->addWidget(langBox);
    connect(langBox, &QComboBox::currentIndexChanged, this, [](int idx) {
        const QStringList codes = {QStringLiteral("en"), QStringLiteral("fr"),
                                   QStringLiteral("ar"), QStringLiteral("es")};
        Settings store(Paths::settingsFile());
        store.load();
        store.set(QStringLiteral("general/language"), codes.value(idx));
        store.save();
        ThemeManager::applyLocaleDirection(codes.value(idx));
    });
    addPage(langPage);

    // ---- Page 2: theme + legal/notice ----
    QWizardPage* themePage = new QWizardPage;
    themePage->setTitle(tr("Appearance"));
    auto* themeLayout = new QVBoxLayout(themePage);
    auto* systemRadio = new QRadioButton(tr("Follow system"), themePage);
    auto* lightRadio = new QRadioButton(tr("Light"), themePage);
    auto* darkRadio = new QRadioButton(tr("Dark"), themePage);
    systemRadio->setChecked(true);
    themeLayout->addWidget(systemRadio);
    themeLayout->addWidget(lightRadio);
    themeLayout->addWidget(darkRadio);
    connect(systemRadio, &QRadioButton::toggled, this, [this, lightRadio, darkRadio](bool on) {
        m_theme = on ? QStringLiteral("system")
                     : (lightRadio->isChecked() ? QStringLiteral("light")
                                                : QStringLiteral("dark"));
    });
    connect(lightRadio, &QRadioButton::toggled, this, [this, systemRadio](bool on) {
        if (on) m_theme = QStringLiteral("light");
        else if (!systemRadio->isChecked()) m_theme = QStringLiteral("dark");
    });
    connect(darkRadio, &QRadioButton::toggled, this, [this, systemRadio](bool on) {
        if (on) m_theme = QStringLiteral("dark");
        else if (!systemRadio->isChecked()) m_theme = QStringLiteral("light");
    });
    themeLayout->addWidget(new QLabel(
        tr("Offline accounts only work in singleplayer, LAN and servers with "
           "online-mode=false. Buying the game supports Mojang."),
        themePage));
    addPage(themePage);

    // ---- Page 3: offline account ----
    QWizardPage* accountPage = new QWizardPage;
    accountPage->setTitle(tr("Create your first account (offline)"));
    auto* accountLayout = new QVBoxLayout(accountPage);
    accountLayout->addWidget(new QLabel(
        tr("Enter a username (3-16 characters, letters, digits, underscore). "
           "Offline accounts need no login."), accountPage));
    auto* nameEdit = new QLineEdit(accountPage);
    accountLayout->addWidget(nameEdit);
    connect(nameEdit, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_username = t;
        m_createOfflineAccount = !t.isEmpty();
    });
    accountLayout->addWidget(new QLabel(
        tr("You can add Microsoft accounts later via Accounts → Manage."), accountPage));
    addPage(accountPage);

    // ---- Page 4: first version ----
    QWizardPage* versionPage = new QWizardPage;
    versionPage->setTitle(tr("Create your first instance"));
    auto* versionLayout = new QVBoxLayout(versionPage);
    auto* versionBox = new QComboBox(versionPage);
    const auto versions = Minecraft::MojangManifest::load(!Net::NetJob::isForcedOffline());
    for (const auto& v : versions) {
        if (v.type == QStringLiteral("release")) versionBox->addItem(v.id);
    }
    versionLayout->addWidget(new QLabel(tr("Minecraft version:"), versionPage));
    versionLayout->addWidget(versionBox);
    connect(versionBox, &QComboBox::currentTextChanged, this,
            [this](const QString& t) { m_versionId = t; });
    addPage(versionPage);
}

void FirstRunWizard::accept() {
    Settings store(Paths::settingsFile());
    store.load();
    if (m_theme != QStringLiteral("system"))
        store.set(QStringLiteral("ui/theme"), m_theme);
    store.save();

    if (m_createOfflineAccount && !m_username.isEmpty()) {
        QString err;
        const Accounts::Account account =
            Accounts::Account::offline(m_username, &err);
        if (account.isValid() && Accounts::AccountStore::instance().addAccount(account, &err)) {
            Accounts::AccountStore::instance().save(&err);
        }
    }
    if (!m_versionId.isEmpty()) {
        Minecraft::InstanceList list;
        QString err;
        Minecraft::Instance* inst = list.create(
            m_versionId + QStringLiteral("-") +
                QString::number(QDateTime::currentSecsSinceEpoch() % 10000),
            m_versionId, m_versionId, &err);
        if (inst) {
            // Cache the version JSON for the new instance.
            // (The version list refresh task fetches it on demand.)
        }
    }
    QWizard::accept();
}

}  // namespace OpenBlock
