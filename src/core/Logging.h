// core/Logging.h — launcher logging with rotation + an observable in-memory store.
#pragma once

#include <QDateTime>
#include <QObject>
#include <QMutex>
#include <QString>
#include <QStringList>

namespace OpenBlock {

/// Overload helper so OBLOG_* macros accept both const char* literals and QString.
inline QString obLogArg(const char* s) { return QString::fromUtf8(s); }
inline QString obLogArg(const QString& s) { return s; }
inline QString obLogArg(const QByteArray& s) { return QString::fromUtf8(s); }

enum class LogLevel { Trace, Debug, Info, Warn, Error, Fatal };

struct LogLine {
    QDateTime time;
    LogLevel level = LogLevel::Info;
    QString category;   // e.g. "launcher", "net", "game:<instance>"
    QString message;
};

/// Central log sink: ring buffer for the UI + rotating files on disk.
/// Thread-safe. Installed as Qt message handler for the app's own messages.
class LogStore : public QObject {
    Q_OBJECT
   public:
    static LogStore& instance();

    void setLogFile(const QString& path);
    /// Append a line (thread-safe).
    void append(LogLevel level, const QString& category, const QString& message);
    /// Recent lines (for console/pane init).
    QList<LogLine> recent(int maxLines = 2000) const;
    /// All lines joined as text (for "export logs").
    QString joinedText() const;
    void clear();
    void setMaxMemoryLines(int n) { m_maxMemory = n; }

    /// Installs qInstallMessageHandler routing Qt logs into the store.
    void installQtMessageHandler();

    static QString levelToString(LogLevel lvl);
    static LogLevel levelFromString(const QString& s);

   Q_SIGNALS:
    void lineAdded(const OpenBlock::LogLine& line);

   private:
    LogStore() = default;
    void rotateIfNeeded();
    void writeToFile(const LogLine& line);

    mutable QMutex m_mutex;
    QList<LogLine> m_lines;
    int m_maxMemory = 5000;
    QString m_filePath;
    qint64 m_fileBytes = 0;
};

/// Convenience macros (thread-safe append; cheap when disabled).
#define OBLOG_TRACE(cat, ...) OpenBlock::LogStore::instance().append(OpenBlock::LogLevel::Trace, OpenBlock::obLogArg(cat), OpenBlock::obLogArg(__VA_ARGS__))
#define OBLOG_DEBUG(cat, ...) OpenBlock::LogStore::instance().append(OpenBlock::LogLevel::Debug, OpenBlock::obLogArg(cat), OpenBlock::obLogArg(__VA_ARGS__))
#define OBLOG_INFO(cat, ...)  OpenBlock::LogStore::instance().append(OpenBlock::LogLevel::Info, OpenBlock::obLogArg(cat), OpenBlock::obLogArg(__VA_ARGS__))
#define OBLOG_WARN(cat, ...)  OpenBlock::LogStore::instance().append(OpenBlock::LogLevel::Warn, OpenBlock::obLogArg(cat), OpenBlock::obLogArg(__VA_ARGS__))
#define OBLOG_ERROR(cat, ...) OpenBlock::LogStore::instance().append(OpenBlock::LogLevel::Error, OpenBlock::obLogArg(cat), OpenBlock::obLogArg(__VA_ARGS__))

}  // namespace OpenBlock
