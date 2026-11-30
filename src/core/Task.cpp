// core/Task.cpp
#include "Task.h"

#include <QCoreApplication>
#include <QFutureWatcher>
#include <QLoggingCategory>
#include <QMutex>
#include <QPointer>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>

namespace OpenBlock {

Task::Task(QObject* parent) : QObject(parent) {}

void Task::start() {
    if (m_state != TaskState::Created) return;
    m_state = TaskState::Running;
    Q_EMIT started();
    if (useThreadPool()) {
        startThreadPool();
    } else {
        // Event-loop driven subclasses override start() entirely; the base never
        // reaches here.
        emitFinished(false, QStringLiteral("Task did not implement start()"));
    }
}

void Task::abort() { m_aborted.store(true); }

void Task::startThreadPool() {
    // Keep a self-reference alive for the duration of the pool run.
    auto self = std::shared_ptr<Task>(this, [](Task*) {});  // non-owning guard
    auto* watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, self, watcher] {
        watcher->deleteLater();
        finalize();
        if (m_aborted.load() && m_state == TaskState::Running) {
            emitFinished(false, QStringLiteral("Aborted"));
        } else if (m_state == TaskState::Running) {
            // execute() implementations finish via succeed()/fail(); if they did not
            // (a plain, successful execute), treat as success.
            succeed();
        }
    });
    watcher->setFuture(QtConcurrent::run(QThreadPool::globalInstance(),
                                         [this, self] { execute(); }));
}

void Task::setProgress(qint64 current, qint64 total) {
    m_progressCurrent = current;
    m_progressTotal = total;
    Q_EMIT progressChanged(m_progressCurrent, m_progressTotal);
}

void Task::setStatusText(const QString& text) {
    m_status = text;
    Q_EMIT statusChanged(text);
}

void Task::emitLog(const QString& line) { Q_EMIT logLine(line); }

void Task::emitFinished(bool success, const QString& reason) {
    if (m_state == TaskState::Succeeded || m_state == TaskState::Failed ||
        m_state == TaskState::Aborted)
        return;
    m_state = success ? TaskState::Succeeded : (m_aborted.load() ? TaskState::Aborted
                                                                        : TaskState::Failed);
    if (!success) m_failReason = reason;
    Q_EMIT finished(success, reason);
}

void Task::succeed() { emitFinished(true, {}); }
void Task::fail(const QString& reason) { emitFinished(false, reason); }
void Task::abortAndFail(const QString& reason) {
    m_aborted.store(true);
    emitFinished(false, reason);
}

// ------------------------------------------------------------ SequentialTask
SequentialTask::SequentialTask(const QList<TaskPtr>& tasks, const QString& name, QObject* parent)
    : Task(parent) {
    setStatusText(name);
    for (const auto& t : tasks) addTask(t);
}

SequentialTask::SequentialTask(const QString& name, QObject* parent) : Task(parent) {
    setStatusText(name);
}

void SequentialTask::addTask(TaskPtr task) {
    if (task) m_tasks.push_back(std::move(task));
}

void SequentialTask::start() {
    if (m_state != TaskState::Created) return;
    m_state = TaskState::Running;
    Q_EMIT started();
    m_running = true;
    runNext();
}

void SequentialTask::runNext() {
    if (m_aborted.load()) {
        emitFinished(false, QStringLiteral("Aborted"));
        return;
    }
    if (m_index >= m_tasks.size()) {
        emitFinished(true, {});
        return;
    }
    TaskPtr current = m_tasks[m_index];
    setProgress(qint64(m_index), qint64(m_tasks.size()));
    connect(current.get(), &Task::finished, this, [this, current](bool success, const QString& reason) {
        Q_UNUSED(current);
        if (success) {
            ++m_index;
            runNext();
        } else {
            emitFinished(false, reason);
        }
    });
    current->start();
}

void SequentialTask::abort() {
    Task::abort();
    if (m_index < m_tasks.size()) m_tasks[m_index]->abort();
}

// ------------------------------------------------------------ ConcurrentTask
ConcurrentTask::ConcurrentTask(const QList<TaskPtr>& tasks, const QString& name, int maxConcurrent,
                               QObject* parent)
    : Task(parent), m_maxConcurrent(qMax(1, maxConcurrent)) {
    setStatusText(name);
    for (const auto& t : tasks) addTask(t);
}

ConcurrentTask::ConcurrentTask(const QString& name, int maxConcurrent, QObject* parent)
    : Task(parent), m_maxConcurrent(qMax(1, maxConcurrent)) {
    setStatusText(name);
}

void ConcurrentTask::addTask(TaskPtr task, bool optional) {
    if (!task) return;
    m_tasks.push_back({std::move(task), optional, false});
}

void ConcurrentTask::start() {
    if (m_state != TaskState::Created) return;
    m_state = TaskState::Running;
    Q_EMIT started();
    m_started = true;
    for (const SubTask& s : m_tasks) {
        connect(s.task.get(), &Task::progressChanged, this,
                [this](qint64, qint64) { updateAggregateProgress(); });
    }
    if (m_tasks.isEmpty()) {
        emitFinished(true, {});
        return;
    }
    schedule();
}

void ConcurrentTask::schedule() {
    while (m_active.size() < m_maxConcurrent && m_doneCount + m_active.size() < m_tasks.size()) {
        // find next not-done, not-active task
        int startedCount = m_doneCount + int(m_active.size());
        const SubTask& next = m_tasks[startedCount];
        m_active.push_back(next.task.get());
        connect(next.task.get(), &Task::finished, this, &ConcurrentTask::onSubFinished);
        next.task->start();
    }
}

void ConcurrentTask::onSubFinished() {
    auto* task = qobject_cast<Task*>(sender());
    for (int i = int(m_active.size()) - 1; i >= 0; --i) {
        if (m_active[i].data() == task) m_active.removeAt(i);
    }
    ++m_doneCount;
    updateAggregateProgress();
    if (task && !task->succeeded()) {
        const bool optional = [&] {
            for (const SubTask& s : m_tasks)
                if (s.task.get() == task) return s.optional;
            return false;
        }();
        if (!optional && m_firstFailReason.isEmpty()) m_firstFailReason = task->failReason();
    }
    if (m_doneCount >= m_tasks.size()) {
        if (!m_firstFailReason.isEmpty() && !m_aborted.load()) {
            emitFinished(false, m_firstFailReason);
        } else {
            emitFinished(true, {});
        }
    } else {
        schedule();
    }
}

void ConcurrentTask::updateAggregateProgress() {
    qint64 cur = 0, tot = 0;
    for (const SubTask& t : m_tasks) {
        cur += t.task->currentProgress();
        tot += qMax(t.task->totalProgress(), t.task->currentProgress());
    }
    setProgress(cur, tot);
}

void ConcurrentTask::abort() {
    Task::abort();
    for (const auto& a : m_active)
        if (a) a->abort();
}

// -------------------------------------------------------------- TaskManager
TaskManager& TaskManager::instance() {
    static TaskManager mgr;
    return mgr;
}

void TaskManager::addTask(const TaskPtr& task, const QString& displayTitle) {
    if (!task) return;
    {
        QMutexLocker lock(&m_mutex);
        m_tasks.push_back({task, displayTitle.isEmpty() ? task->statusText() : displayTitle});
    }
    Q_EMIT taskAdded(displayTitle.isEmpty() ? task->statusText() : displayTitle);
    connect(task.get(), &Task::progressChanged, this, [this]() { emitOverall(); });
    connect(task.get(), &Task::statusChanged, this, [this](const QString&) { emitOverall(); });
    connect(task.get(), &Task::finished, this, [this, task](bool success) {
        {
            QMutexLocker lock(&m_mutex);
            for (int i = 0; i < m_tasks.size(); ++i)
                if (m_tasks[i].task == task) m_tasks.removeAt(i);
        }
        Q_EMIT taskFinished(success);
        emitOverall();
    });
    // Kick the task off unless it already started.
    if (task->state() == TaskState::Created) task->start();
    emitOverall();
}

void TaskManager::emitOverall() {
    // implemented below via lambda declaration order
    int active = 0;
    double fraction = 0.0;
    {
        QMutexLocker lock(&m_mutex);
        active = int(m_tasks.size());
        if (active > 0) {
            qint64 cur = 0, tot = 0;
            for (const Entry& e : m_tasks) {
                cur += e.task->currentProgress();
                tot += e.task->totalProgress();
            }
            fraction = tot > 0 ? double(cur) / double(tot) : 0.0;
        }
    }
    Q_EMIT overallProgressChanged(active, fraction);
}

QList<TaskPtr> TaskManager::runningTasks() const {
    QMutexLocker lock(&m_mutex);
    QList<TaskPtr> out;
    for (const Entry& e : m_tasks) out.push_back(e.task);
    return out;
}

void TaskManager::abortAll() {
    QList<TaskPtr> tasks = runningTasks();
    for (const TaskPtr& t : tasks) t->abort();
}

}  // namespace OpenBlock
