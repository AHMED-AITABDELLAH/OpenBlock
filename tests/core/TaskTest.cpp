// tests/core/TaskTest.cpp — task composition, progress, abort.
#include <QtTest/QtTest>

#include "core/Task.h"

#include <QEventLoop>
#include <QThreadPool>

using namespace OpenBlock;

namespace {
/// Sleeps in small increments so abort() is honored mid-flight.
class SleepTask : public Task {
   public:
    explicit SleepTask(int ms, bool* abortFlagObserved = nullptr)
        : m_ms(ms), m_abortObserved(abortFlagObserved) {}
    void execute() override {
        const int step = 10;
        for (int t = 0; t < m_ms; t += step) {
            if (isAborted()) {
                if (m_abortObserved) *m_abortObserved = true;
                return;
            }
            QTest::qSleep(step);
            setProgress(t, m_ms);
        }
        if (m_abortObserved) *m_abortObserved = isAborted();
    }
   private:
    int m_ms;
    bool* m_abortObserved;
};

/// Fails with a reason.
class FailTask : public Task {
   public:
    explicit FailTask(const QString& why) : m_why(why) {}
    void execute() override { fail(m_why); }
   private:
    QString m_why;
};

class InstantTask : public Task {
   public:
    void execute() override { setProgress(1, 1); }
};
}  // namespace

class TaskTest : public QObject {
    Q_OBJECT
   private slots:
    void sequentialRunsInOrder() {
        QList<int> order;
        SequentialTask seq("seq");
        for (int i = 0; i < 3; ++i) {
            auto* t = new InstantTask();
            QObject::connect(t, &Task::finished, [&, i](bool) { order.push_back(i); });
            seq.addTask(TaskPtr(t));
        }
        QEventLoop loop;
        bool ok = false;
        QObject::connect(&seq, &Task::finished, [&](bool success, const QString&) {
            ok = success;
            loop.quit();
        });
        seq.start();
        loop.exec();
        QVERIFY(ok);
        QCOMPARE(order, (QList<int>{0, 1, 2}));
    }

    void sequentialFailFast() {
        SequentialTask seq("seq");
        seq.addTask(TaskPtr(new InstantTask()));
        seq.addTask(TaskPtr(new FailTask("boom")));
        auto* afterFail = new InstantTask();
        QPointer<Task> guard(afterFail);
        seq.addTask(TaskPtr(afterFail));
        QEventLoop loop;
        QString reason;
        QObject::connect(&seq, &Task::finished, [&](bool ok, const QString& r) {
            reason = r;
            loop.quit();
        });
        seq.start();
        loop.exec();
        QVERIFY(!reason.isEmpty());
        QCOMPARE(reason, QStringLiteral("boom"));
        // Third task must NOT have run (fail-fast).
        QTest::qWait(50);
        QVERIFY(guard.isNull() || guard->state() == TaskState::Created);
    }

    void concurrentAllSucceed() {
        ConcurrentTask group("group", 3);
        for (int i = 0; i < 10; ++i) group.addTask(TaskPtr(new InstantTask()));
        QEventLoop loop;
        bool ok = false;
        QObject::connect(&group, &Task::finished, [&](bool success, const QString&) {
            ok = success;
            loop.quit();
        });
        group.start();
        loop.exec();
        QVERIFY(ok);
        QCOMPARE(group.taskCount(), 10);
    }

    void concurrentBoundedParallelism() {
        QThreadPool::globalInstance()->setMaxThreadCount(8);
        ConcurrentTask group("group", 2);
        std::atomic<int> peak{0};
        std::atomic<int> cur{0};
        // 4 sleeping tasks with max 2 concurrent → observed peak must be <= 2.
        class PeakTask : public Task {
           public:
            PeakTask(std::atomic<int>* cur, std::atomic<int>* peak) : m_c(cur), m_p(peak) {}
            void execute() override {
                (*m_c)++;
                int c = m_c->load();
                int p = m_p->load();
                while (c > p && !m_p->compare_exchange_weak(p, c)) {}
                QTest::qSleep(30);
                (*m_c)--;
            }
           private:
            std::atomic<int>* m_c;
            std::atomic<int>* m_p;
        };
        for (int i = 0; i < 4; ++i) group.addTask(TaskPtr(new PeakTask(&cur, &peak)));
        QEventLoop loop;
        QObject::connect(&group, &Task::finished, [&](bool) { loop.quit(); });
        group.start();
        loop.exec();
        QVERIFY(peak.load() <= 2);
        QVERIFY(peak.load() >= 1);
    }

    void abortStopsTask() {
        bool observed = false;
        auto task = TaskPtr(new SleepTask(1000, &observed));
        QEventLoop loop;
        bool finishedOk = false;
        QObject::connect(task.get(), &Task::finished, [&](bool ok, const QString& reason) {
            finishedOk = ok;
            QVERIFY(!reason.isEmpty());
            loop.quit();
        });
        task->start();
        QTest::qWait(100);
        task->abort();
        loop.exec();
        QVERIFY(!finishedOk);
        QVERIFY(observed);
    }

    void progressAggregation() {
        ConcurrentTask group("agg", 2);
        qint64 lastCurrent = -1, lastTotal = -1;
        for (int i = 0; i < 3; ++i) {
            auto* t = new SleepTask(100);
            QObject::connect(t, &Task::progressChanged, [&](qint64) {});
            group.addTask(TaskPtr(t));
        }
        QObject::connect(&group, &Task::progressChanged,
                         [&](qint64 c, qint64 t) {
                             lastCurrent = c;
                             lastTotal = t;
                         });
        QEventLoop loop;
        QObject::connect(&group, &Task::finished, [&](bool) { loop.quit(); });
        group.start();
        loop.exec();
        QVERIFY(lastTotal > 0);
        QVERIFY(lastCurrent >= 0);
    }

    void taskManagerTracks() {
        auto& mgr = TaskManager::instance();
        auto t = TaskPtr(new SleepTask(200));
        mgr.addTask(t, "test task");
        QTest::qWait(50);
        QVERIFY(!mgr.runningTasks().isEmpty());
        QEventLoop loop;
        QObject::connect(&mgr, &TaskManager::taskFinished, [&](bool) { loop.quit(); });
        loop.exec();
        QTest::qWait(50);
        QVERIFY(mgr.runningTasks().isEmpty());
    }
};

QTEST_MAIN(TaskTest)
#include "TaskTest.moc"
