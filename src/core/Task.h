// core/Task.h — composable, cancellable, progress-reporting tasks used by every long operation.
#pragma once

#include <QList>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QString>
#include <atomic>
#include <memory>

namespace OpenBlock {

enum class TaskState { Created, Running, Succeeded, Failed, Aborted };

/// Base task. Subclasses either override `start()` for event-loop-driven work
/// (network) or `execute()` for thread-pool work.
class Task : public QObject {
    Q_OBJECT
   public:
    explicit Task(QObject* parent = nullptr);
    ~Task() override = default;

    /// Begin the task. Emits started() exactly once; finished() exactly once.
    virtual void start();
    /// Cooperative cancellation — MUST be safe to call from any thread.
    virtual void abort();

    TaskState state() const { return m_state; }
    bool isRunning() const { return m_state == TaskState::Running; }
    bool isAborted() const { return m_aborted.load(); }
    bool succeeded() const { return m_state == TaskState::Succeeded; }
    QString failReason() const { return m_failReason; }
    QString statusText() const { return m_status; }

    qint64 currentProgress() const { return m_progressCurrent; }
    qint64 totalProgress() const { return m_progressTotal; }
    double progressFraction() const {
        return m_progressTotal > 0 ? double(m_progressCurrent) / double(m_progressTotal) : 0.0;
    }

    /// Whether the task runs `execute()` on the thread pool (default true when
    /// start() is not overridden).
    virtual bool useThreadPool() const { return true; }

   Q_SIGNALS:
    void started();
    /// Overall byte/step progress (current, total). Use 0 total for indeterminate.
    void progressChanged(qint64 current, qint64 total);
    /// Human-readable one-line status changes (shown in the task panel).
    void statusChanged(const QString& status);
    /// Verbose log lines (console/file).
    void logLine(const QString& line);
    /// Emitted exactly once with the final result.
    void finished(bool success, const QString& reason);

   protected:
    /// Called on a worker thread by the default start() (when useThreadPool()).
    virtual void execute() {}
    /// Called back on the caller thread after execute() completes/fails.
    virtual void finalize() {}

    void startThreadPool();
    void setProgress(qint64 current, qint64 total);
    void setStatusText(const QString& text);
    /// Finish helpers — idempotent, safe from any thread (queues on the owner thread).
    void succeed();
    void fail(const QString& reason);
    void abortAndFail(const QString& reason);
    /// Emit a log line from any thread.
    void emitLog(const QString& line);

    std::atomic_bool m_aborted{false};

   protected:
    /// Internal: emit finished exactly once with the final state (subclasses may
    /// finish early, e.g. from lambda-driven flows).
    void emitFinished(bool success, const QString& reason);
    TaskState m_state = TaskState::Created;
    QString m_status;
    QString m_failReason;
    qint64 m_progressCurrent = 0;
    qint64 m_progressTotal = 0;
};

using TaskPtr = std::shared_ptr<Task>;

/// Runs subtasks in order; aborts the chain on the first failure (fail-fast, like Prism).
class SequentialTask : public Task {
    Q_OBJECT
   public:
    SequentialTask(const QList<TaskPtr>& tasks, const QString& name, QObject* parent = nullptr);
    explicit SequentialTask(const QString& name, QObject* parent = nullptr);
    void start() override;
    void abort() override;
    void addTask(TaskPtr task);
    int taskCount() const { return int(m_tasks.size()); }

   protected:
    void runNext();

   private:
    QList<TaskPtr> m_tasks;
    int m_index = 0;
    bool m_running = false;
};

/// Runs subtasks with bounded concurrency; completes when all have completed.
/// Progress = sum of subtask progress. Fails if any required subtask failed
/// (optional tasks — `optional=true` — do not fail the group).
class ConcurrentTask : public Task {
    Q_OBJECT
   public:
    ConcurrentTask(const QList<TaskPtr>& tasks, const QString& name, int maxConcurrent,
                   QObject* parent = nullptr);
    explicit ConcurrentTask(const QString& name, int maxConcurrent, QObject* parent = nullptr);
    void start() override;
    void abort() override;
    void addTask(TaskPtr task, bool optional = false);
    int taskCount() const { return int(m_tasks.size()); }
    int activeCount() const { return int(m_active.size()); }

   private:
    void schedule();
    void onSubFinished();
    void updateAggregateProgress();

    struct SubTask {
        TaskPtr task;
        bool optional = false;
        bool done = false;
    };
    QList<SubTask> m_tasks;
    QList<QPointer<Task>> m_active;
    int m_maxConcurrent;
    qint64 m_total = 0;
    qint64 m_current = 0;
    int m_doneCount = 0;
    bool m_started = false;
    QString m_firstFailReason;
};

/// Global registry: tracks running tasks for the UI task/progress panel.
class TaskManager : public QObject {
    Q_OBJECT
   public:
    static TaskManager& instance();
    void addTask(const TaskPtr& task, const QString& displayTitle = {});
    QList<TaskPtr> runningTasks() const;
    void abortAll();

   Q_SIGNALS:
    void taskAdded(const QString& title);
    void taskFinished(bool success);
    void overallProgressChanged(int activeTasks, double fraction);

   private:
    TaskManager() = default;
    void emitOverall();
    struct Entry {
        TaskPtr task;
        QString title;
    };
    QList<Entry> m_tasks;
    mutable QMutex m_mutex;
};

}  // namespace OpenBlock
