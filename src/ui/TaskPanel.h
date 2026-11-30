// ui/TaskPanel.h — global task/progress panel: running tasks with progress + abort.
#pragma once

#include "../core/Task.h"

#include <QHash>
#include <QWidget>

class QLabel;
class QListWidget;
class QListWidgetItem;
class QProgressBar;
class QVBoxLayout;

namespace OpenBlock {

/// Dockable panel showing all running tasks (from TaskManager) with progress bars
/// and a cancel button each. Non-blocking: updates via signals only.
class TaskPanel : public QWidget {
    Q_OBJECT
   public:
    explicit TaskPanel(QWidget* parent = nullptr);

   private Q_SLOTS:
    void rebuild();
    void onTaskFinished(bool success);

   private:
    QListWidget* m_list = nullptr;
    QLabel* m_summary = nullptr;
    // item -> task pointer (weak: TaskManager keeps them alive while running)
    QHash<QListWidgetItem*, QPointer<Task>> m_rows;
};

}  // namespace OpenBlock
