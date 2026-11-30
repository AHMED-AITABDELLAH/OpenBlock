// ui/SettingsDialog.cpp — pages bound to the global Settings store.
#include "SettingsDialog.h"

#include "../core/Paths.h"
#include "../core/Settings.h"
#include "../minecraft/Instance.h"

#include <QCheckBox>
#include <QLabel>
#include <QComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

namespace OpenBlock {

namespace {
Settings* store() { return Minecraft::AppSettings(); }
}  // namespace

SettingsDialog::SettingsDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Settings"));
    resize(520, 480);
    auto* layout = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    layout->addWidget(tabs);

    // ---- General ----
    auto* general = new QWidget(this);
    auto* gForm = new QFormLayout(general);
    m_theme = new QComboBox(general);
    m_theme->addItems({tr("System"), tr("Light"), tr("Dark")});
    gForm->addRow(tr("Theme"), m_theme);
    m_portableNote = new QLabel(this);
    m_portableNote->setText(Paths::isPortable()
                                ? tr("Portable mode active (data beside the executable)")
                                : tr("Data directory: %1").arg(Paths::root()));
    m_portableNote->setWordWrap(true);
    gForm->addRow(QString(), m_portableNote);
    tabs->addTab(general, tr("General"));

    // ---- Network ----
    auto* network = new QWidget(this);
    auto* nForm = new QFormLayout(network);
    m_forceOffline = new QCheckBox(tr("Force offline mode (block all network calls)"), network);
    nForm->addRow(m_forceOffline);
    m_timeout = new QSpinBox(network);
    m_timeout->setRange(1000, 120000);
    m_timeout->setSuffix(QStringLiteral(" ms"));
    nForm->addRow(tr("Request timeout"), m_timeout);
    m_retries = new QSpinBox(network);
    m_retries->setRange(0, 10);
    nForm->addRow(tr("Retries per file"), m_retries);
    m_proxyType = new QComboBox(network);
    m_proxyType->addItems({tr("None"), QStringLiteral("HTTP"), QStringLiteral("SOCKS5")});
    nForm->addRow(tr("Proxy"), m_proxyType);
    m_proxyHost = new QLineEdit(network);
    nForm->addRow(tr("Proxy host"), m_proxyHost);
    m_proxyPort = new QSpinBox(network);
    m_proxyPort->setRange(0, 65535);
    m_proxyPort->setValue(8080);
    nForm->addRow(tr("Proxy port"), m_proxyPort);
    m_userAgent = new QLineEdit(network);
    nForm->addRow(tr("User agent"), m_userAgent);
    tabs->addTab(network, tr("Network"));

    // ---- Minecraft / Java ----
    auto* mc = new QWidget(this);
    auto* mForm = new QFormLayout(mc);
    m_ramMin = new QSpinBox(mc);
    m_ramMin->setRange(256, 32768);
    m_ramMin->setSuffix(QStringLiteral(" MiB"));
    m_ramMax = new QSpinBox(mc);
    m_ramMax->setRange(512, 32768);
    m_ramMax->setSuffix(QStringLiteral(" MiB"));
    mForm->addRow(tr("Minimum memory"), m_ramMin);
    mForm->addRow(tr("Maximum memory"), m_ramMax);
    m_javaPath = new QLineEdit(mc);
    m_javaPath->setPlaceholderText(tr("Auto-detect / auto-download per version"));
    mForm->addRow(tr("Java path override"), m_javaPath);
    tabs->addTab(mc, tr("Minecraft"));

    auto* closeBtn = new QPushButton(tr("Save"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    layout->addWidget(closeBtn);

    load();
}

void SettingsDialog::load() {
    if (!store()) return;
    m_forceOffline->setChecked(store()->getBool(QStringLiteral("network/forceOfflineMode")));
    m_timeout->setValue(store()->getInt(QStringLiteral("network/timeoutMs"), 20000));
    m_retries->setValue(store()->getInt(QStringLiteral("network/retries"), 2));
    const QString proxy = store()->getString(QStringLiteral("network/proxyType"));
    m_proxyType->setCurrentIndex(proxy.isEmpty() ? 0 : (proxy == u"socks5" ? 2 : 1));
    m_proxyHost->setText(store()->getString(QStringLiteral("network/proxyHost")));
    m_proxyPort->setValue(store()->getInt(QStringLiteral("network/proxyPort"), 8080));
    m_userAgent->setText(store()->getString(QStringLiteral("network/userAgent")));
    m_ramMin->setValue(store()->getInt(QStringLiteral("minecraft/ram/min"), 512));
    m_ramMax->setValue(store()->getInt(QStringLiteral("minecraft/ram/max"), 2048));
    m_javaPath->setText(store()->getString(QStringLiteral("minecraft/java/path")));
    const QString theme = store()->getString(QStringLiteral("ui/theme"), QStringLiteral("system"));
    m_theme->setCurrentIndex(theme == u"light" ? 1 : (theme == u"dark" ? 2 : 0));
}

void SettingsDialog::accept() {
    if (!store()) return QDialog::reject();
    store()->set(QStringLiteral("network/forceOfflineMode"), m_forceOffline->isChecked());
    store()->set(QStringLiteral("network/timeoutMs"), m_timeout->value());
    store()->set(QStringLiteral("network/retries"), m_retries->value());
    store()->set(QStringLiteral("network/proxyType"),
                 m_proxyType->currentIndex() == 0
                     ? QString()
                     : (m_proxyType->currentIndex() == 2 ? QStringLiteral("socks5")
                                                         : QStringLiteral("http")));
    store()->set(QStringLiteral("network/proxyHost"), m_proxyHost->text());
    store()->set(QStringLiteral("network/proxyPort"), m_proxyPort->value());
    store()->set(QStringLiteral("network/userAgent"), m_userAgent->text());
    store()->set(QStringLiteral("minecraft/ram/min"), m_ramMin->value());
    store()->set(QStringLiteral("minecraft/ram/max"), m_ramMax->value());
    store()->set(QStringLiteral("minecraft/java/path"), m_javaPath->text());
    store()->set(QStringLiteral("ui/theme"),
                 m_theme->currentIndex() == 1
                     ? QStringLiteral("light")
                     : (m_theme->currentIndex() == 2 ? QStringLiteral("dark")
                                                     : QStringLiteral("system")));
    QString err;
    if (!store()->save(&err)) {
        QMessageBox::warning(this, tr("Settings"), err);
        return;
    }
    QDialog::accept();
}

}  // namespace OpenBlock
