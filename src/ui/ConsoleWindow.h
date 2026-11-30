// ui/ConsoleWindow.h — live game console: colour-coded output, filter, search,
// copy, clear, auto-scroll, kill process, optional mclo.gs upload.
#pragma once

#include "../launch/LaunchTask.h"

#include <QPlainTextEdit>
#include <QWidget>

class QLineEdit;
class QPushButton;
class QCheckBox;
class QLabel;

namespace OpenBlock {

class ConsoleWindow : public QWidget {
    Q_OBJECT
   public:
    enum class Level { Info, Warn, Error, Message };
    explicit ConsoleWindow(QWidget* parent = nullptr);
    /// Attach a running launch: wires output/exit signals and enables Kill.
    void attachLaunch(Launch::LaunchTask* task);

   public Q_SLOTS:
    void appendLine(const QString& line);

   private Q_SLOTS:
    void applyFilter();
    void copyAll();
    void uploadToMclogs();

   private:

    QPlainTextEdit* m_text = nullptr;
    QLineEdit* m_filter = nullptr;
    QCheckBox* m_autoScroll = nullptr;
    QPushButton* m_killBtn = nullptr;
    QPushButton* m_uploadBtn = nullptr;
    QLabel* m_status = nullptr;
    QPointer<Launch::LaunchTask> m_task;
    QStringList m_allLines;  // unfiltered history (for filter re-apply)
};

}  // namespace OpenBlock
