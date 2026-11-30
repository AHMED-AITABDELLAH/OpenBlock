// ui/TaskPanel.cpp
#include "TaskPanel.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace OpenBlock {

TaskPanel::TaskPanel(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    m_summary = new QLabel(tr("No running tasks"), this);
    m_summary->setStyleSheet(QStringLiteral("color: #888;"));
    layout->addWidget(m_summary);
    m_list = new QListWidget(this);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setUniformItemSizes(true);
    m_list->setStyleSheet(
        QStringLiteral("QListWidget::item { border-bottom: 1px solid #333; }"));
    layout->addWidget(m_list, 1);

    auto& mgr = TaskManager::instance();
    connect(&mgr, &TaskManager::taskAdded, this, &TaskPanel::rebuild);
    connect(&mgr, &TaskManager::taskFinished, this, &TaskPanel::onTaskFinished);
    connect(&mgr, &TaskManager::overallProgressChanged, this, [this](int active, double) {
        m_summary->setText(active > 0
                               ? tr("%1 running task(s)").arg(active)
                               : tr("No running tasks"));
    });
    rebuild();
}

void TaskPanel::rebuild() {
    m_list->clear();
    m_rows.clear();
    const QList<TaskPtr> tasks = TaskManager::instance().runningTasks();
    for (const TaskPtr& task : tasks) {
        auto* item = new QListWidgetItem(m_list);
        item->setSizeHint(QSize(0, 40));
        auto* row = new QWidget;
        auto* lay = new QHBoxLayout(row);
        lay->setContentsMargins(6, 2, 6, 2);
        auto* label = new QLabel(task->statusText(), row);
        label->setFixedWidth(220);
        lay->addWidget(label, 1);
        auto* bar = new QProgressBar(row);
        bar->setRange(0, 1000);
        bar->setValue(int(task->progressFraction() * 1000));
        bar->setFixedWidth(120);
        bar->setTextVisible(false);
        lay->addWidget(bar);
        auto* cancel = new QToolButton(row);
        cancel->setText(QStringLiteral("✕"));
        cancel->setToolTip(tr("Cancel"));
        lay->addWidget(cancel);
        m_list->setItemWidget(item, row);
        m_rows.insert(item, task.get());

        QProgressBar* barPtr = bar;
        connect(task.get(), &Task::progressChanged, this,
                [barPtr](qint64 cur, qint64 tot) {
                    if (tot > 0) barPtr->setValue(int(double(cur) / double(tot) * 1000));
                });
        connect(task.get(), &Task::statusChanged, label, &QLabel::setText);
        connect(cancel, &QToolButton::clicked, task.get(), &Task::abort);
    }
    m_summary->setText(tasks.isEmpty() ? tr("No running tasks")
                                       : tr("%1 running task(s)").arg(tasks.size()));
}

void TaskPanel::onTaskFinished(bool) { rebuild(); }

}  // namespace OpenBlock
