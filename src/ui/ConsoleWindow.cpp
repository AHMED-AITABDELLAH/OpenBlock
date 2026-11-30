// ui/ConsoleWindow.cpp
#include "ConsoleWindow.h"

#include "../crash/CrashAnalyzer.h"

#include "AppConfig.h"

#include "../core/FileSystem.h"
#include "../core/Json.h"
#include "../net/Net.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMetaEnum>
#include <QNetworkReply>
#include <QScrollBar>

#include <QCheckBox>
#include <QColor>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTextCharFormat>
#include <QTimer>

namespace OpenBlock {

namespace {
QColor levelColor(ConsoleWindow::Level l) {
    switch (l) {
        case ConsoleWindow::Level::Error: return QColor(0xff, 0x6b, 0x68);
        case ConsoleWindow::Level::Warn: return QColor(0xff, 0xd5, 0x4f);
        case ConsoleWindow::Level::Message: return QColor(0x82, 0xaa, 0xff);
        case ConsoleWindow::Level::Info: break;
    }
    return QColor(0xd4, 0xd4, 0xd4);
}
}  // namespace

namespace {
ConsoleWindow::Level classifyLine(const QString& line) {
    using Level = ConsoleWindow::Level;
    if (line.contains(QStringLiteral("ERROR")) || line.contains(QStringLiteral("Exception")) ||
        line.contains(QStringLiteral("FATAL")) || line.contains(QStringLiteral("Exception in")))
        return Level::Error;
    if (line.contains(QStringLiteral("WARN")) || line.contains(QStringLiteral("WARNING")))
        return Level::Warn;
    if (line.contains(QStringLiteral("[Render thread/INFO")) ||
        line.contains(QStringLiteral("[main/INFO")))
        return Level::Message;
    return Level::Info;
}
}  // namespace

ConsoleWindow::ConsoleWindow(QWidget* parent) : QWidget(parent) {
    setWindowTitle(tr("Game Console — %1").arg(QString::fromUtf8(OPENBLOCK_APP_NAME)));
    resize(900, 560);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    // Top bar: filter, auto-scroll checkbox, status.
    auto* top = new QHBoxLayout;
    m_filter = new QLineEdit(this);
    m_filter->setPlaceholderText(tr("Filter lines…"));
    m_filter->setClearButtonEnabled(true);
    top->addWidget(m_filter, 1);
    m_autoScroll = new QCheckBox(tr("Auto-scroll"), this);
    m_autoScroll->setChecked(true);
    top->addWidget(m_autoScroll);
    layout->addLayout(top);

    m_text = new QPlainTextEdit(this);
    m_text->setReadOnly(true);
    m_text->setMaximumBlockCount(20000);
    m_text->setFont(QFont(QStringLiteral("monospace"), 9));
    m_text->setStyleSheet(
        QStringLiteral("QPlainTextEdit { background: #14161a; color: #d4d4d4; "
                       "border: 1px solid #2a2d33; }"));
    layout->addWidget(m_text, 1);

    // Bottom bar: status + actions.
    auto* bottom = new QHBoxLayout;
    m_status = new QLabel(tr("Not running"), this);
    m_status->setStyleSheet(QStringLiteral("color: #888;"));
    bottom->addWidget(m_status, 1);
    m_uploadBtn = new QPushButton(tr("Upload to mclo.gs"), this);
    m_uploadBtn->setToolTip(tr("Opt-in: uploads the console log publicly to mclo.gs"));
    bottom->addWidget(m_uploadBtn);
    auto* copyBtn = new QPushButton(tr("Copy"), this);
    bottom->addWidget(copyBtn);
    auto* saveBtn = new QPushButton(tr("Save…"), this);
    bottom->addWidget(saveBtn);
    auto* clearBtn = new QPushButton(tr("Clear"), this);
    bottom->addWidget(clearBtn);
    m_killBtn = new QPushButton(tr("Kill game"), this);
    m_killBtn->setEnabled(false);
    bottom->addWidget(m_killBtn);
    layout->addLayout(bottom);

    connect(m_filter, &QLineEdit::textChanged, this, &ConsoleWindow::applyFilter);
    connect(copyBtn, &QPushButton::clicked, this, &ConsoleWindow::copyAll);
    connect(clearBtn, &QPushButton::clicked, this, [this] {
        m_text->clear();
        m_allLines.clear();
    });
    connect(saveBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Save console log"), QDir::homePath() + QStringLiteral("/console.log"));
        if (!path.isEmpty()) FS::atomicWrite(path, m_text->toPlainText().toUtf8());
    });
    connect(m_killBtn, &QPushButton::clicked, this, [this] {
        if (m_task) m_task->killGame();
    });
    connect(m_uploadBtn, &QPushButton::clicked, this, &ConsoleWindow::uploadToMclogs);
}

void ConsoleWindow::attachLaunch(Launch::LaunchTask* task) {
    m_task = task;
    m_killBtn->setEnabled(true);
    m_status->setText(tr("Game starting…"));
    connect(task, &Launch::LaunchTask::gameOutput, this, &ConsoleWindow::appendLine);
    connect(task, &Launch::LaunchTask::stepChanged, this, [this](Launch::LaunchStep step) {
        QString name;
        switch (step) {
            case Launch::LaunchStep::Preflight: name = tr("Preflight checks"); break;
            case Launch::LaunchStep::Update: name = tr("Downloading updates"); break;
            case Launch::LaunchStep::Natives: name = tr("Extracting natives"); break;
            case Launch::LaunchStep::Launch: name = tr("Starting game"); break;
            case Launch::LaunchStep::Running: name = tr("Game running"); break;
            case Launch::LaunchStep::Done: name = tr("Finished"); break;
            case Launch::LaunchStep::Failed: name = tr("Failed"); break;
        }
        m_status->setText(name);
    });
    connect(task, &Launch::LaunchTask::gameExited, this, [this](int code, QProcess::ExitStatus st) {
        m_killBtn->setEnabled(false);
        if (st != QProcess::CrashExit) {
            m_status->setText(tr("Game exited (code %1)").arg(code));
            return;
        }
        m_status->setText(tr("Game crashed (exit code %1)").arg(code));
        // Analyze the collected output and surface actionable suggestions.
        const Crash::Finding finding =
            Crash::CrashAnalyzer::analyzeText(m_allLines.join(u'\n'));
        if (finding.cause != Crash::Cause::None) {
            QString msg = QStringLiteral("<b>%1</b><br><br>%2<br><ul>")
                              .arg(Crash::CrashAnalyzer::causeName(finding.cause),
                                   finding.title.toHtmlEscaped());
            for (const QString& s : finding.suggestions)
                msg += QStringLiteral("<li>%1</li>").arg(s.toHtmlEscaped());
            msg += QStringLiteral("</ul>");
            QMessageBox::information(this, tr("Crash detected"), msg);
        }
    });
    connect(task, &Task::finished, this, [this] { m_killBtn->setEnabled(false); });
}

void ConsoleWindow::appendLine(const QString& line) {
    m_allLines.append(line);
    if (m_allLines.size() > 20000) m_allLines.removeFirst();
    const QString filter = m_filter->text();
    if (!filter.isEmpty() && !line.contains(filter, Qt::CaseInsensitive)) return;

    const Level level = classifyLine(line);
    QTextCharFormat fmt;
    fmt.setForeground(levelColor(level));
    QTextCursor cursor(m_text->document());
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(line + u'\n', fmt);
    if (m_autoScroll->isChecked()) {
        QScrollBar* bar = m_text->verticalScrollBar();
        bar->setValue(bar->maximum());
    }
}

void ConsoleWindow::applyFilter() {
    m_text->clear();
    const QString filter = m_filter->text();
    for (const QString& line : m_allLines) {
        if (!filter.isEmpty() && !line.contains(filter, Qt::CaseInsensitive)) continue;
        const Level level = classifyLine(line);
        QTextCharFormat fmt;
        fmt.setForeground(levelColor(level));
        QTextCursor cursor(m_text->document());
        cursor.movePosition(QTextCursor::End);
        cursor.insertText(line + u'\n', fmt);
    }
    if (m_autoScroll->isChecked()) {
        QScrollBar* bar = m_text->verticalScrollBar();
        bar->setValue(bar->maximum());
    }
}

void ConsoleWindow::copyAll() {
    QGuiApplication::clipboard()->setText(m_text->toPlainText());
}

void ConsoleWindow::uploadToMclogs() {
    // Opt-in only: paste-style upload to mclo.gs (never automatic).
    const QByteArray log = m_text->toPlainText().toUtf8().left(5 * 1024 * 1024);
    if (log.isEmpty()) {
        QMessageBox::information(this, tr("mclo.gs"), tr("Console is empty."));
        return;
    }
    QNetworkAccessManager* manager = Net::NetJob::accessManager();
    QNetworkRequest req(QUrl(QStringLiteral("https://api.mclo.gs/1/log")));
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  QStringLiteral("application/x-www-form-urlencoded"));
    auto* reply = manager->post(req, QByteArray("content=") + QUrl::toPercentEncoding(QString::fromUtf8(log)));
    m_uploadBtn->setEnabled(false);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        m_uploadBtn->setEnabled(true);
        reply->deleteLater();
        const QJsonObject obj = Json::parseObject(QString::fromUtf8(reply->readAll()).toUtf8());
        if (obj.value(u"success").toBool()) {
            const QString url = obj.value(u"url").toString();
            QGuiApplication::clipboard()->setText(url);
            QMessageBox::information(this, tr("mclo.gs"),
                                     tr("Uploaded: %1 (link copied)").arg(url));
        } else {
            QMessageBox::warning(this, tr("mclo.gs"), tr("Upload failed."));
        }
    });
}

}  // namespace OpenBlock
