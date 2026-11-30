// core/Logging.cpp
#include "Logging.h"

#include <QDir>
#include <QFile>
#include <QTextStream>

namespace OpenBlock {

LogStore& LogStore::instance() {
    static LogStore store;
    return store;
}

QString LogStore::levelToString(LogLevel lvl) {
    switch (lvl) {
        case LogLevel::Trace: return QStringLiteral("TRACE");
        case LogLevel::Debug: return QStringLiteral("DEBUG");
        case LogLevel::Info: return QStringLiteral("INFO");
        case LogLevel::Warn: return QStringLiteral("WARN");
        case LogLevel::Error: return QStringLiteral("ERROR");
        case LogLevel::Fatal: return QStringLiteral("FATAL");
    }
    return QStringLiteral("INFO");
}

LogLevel LogStore::levelFromString(const QString& s) {
    const QString u = s.toUpper();
    if (u == u"TRACE") return LogLevel::Trace;
    if (u == u"DEBUG") return LogLevel::Debug;
    if (u == u"WARN" || u == u"WARNING") return LogLevel::Warn;
    if (u == u"ERROR") return LogLevel::Error;
    if (u == u"FATAL") return LogLevel::Fatal;
    return LogLevel::Info;
}

void LogStore::setLogFile(const QString& path) {
    QMutexLocker lock(&m_mutex);
    m_filePath = path;
    QFile f(path);
    m_fileBytes = f.size();
}

void LogStore::append(LogLevel level, const QString& category, const QString& message) {
    LogLine line{QDateTime::currentDateTime(), level, category, message};
    {
        QMutexLocker lock(&m_mutex);
        m_lines.push_back(line);
        while (m_lines.size() > m_maxMemory) m_lines.removeFirst();
    }
    writeToFile(line);
    Q_EMIT lineAdded(line);
}

void LogStore::writeToFile(const LogLine& line) {
    QMutexLocker lock(&m_mutex);
    if (m_filePath.isEmpty()) return;
    rotateIfNeeded();
    QFile f(m_filePath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append)) {
        const QByteArray text =
            QStringLiteral("[%1] [%2] [%3] %4\n")
                .arg(line.time.toString(u"yyyy-MM-dd hh:mm:ss.zzz"),
                     levelToString(line.level), line.category, line.message)
                .toUtf8();
        f.write(text);
        m_fileBytes += text.size();
    }
}

void LogStore::rotateIfNeeded() {
    constexpr qint64 kRotateAt = 1024 * 1024;  // 1 MiB
    constexpr int kKeep = 5;
    if (m_fileBytes < kRotateAt) return;
    // Shift openblock.{n}.log files and open a fresh one.
    for (int i = kKeep - 1; i >= 1; --i) {
        const QString from = m_filePath + QStringLiteral(".%1").arg(i);
        const QString to = m_filePath + QStringLiteral(".%1").arg(i + 1);
        if (QFile::exists(from)) {
            QFile::remove(to);
            QFile::rename(from, to);
        }
    }
    QFile::remove(m_filePath + QStringLiteral(".1"));
    QFile::rename(m_filePath, m_filePath + QStringLiteral(".1"));
    m_fileBytes = 0;
}

QList<LogLine> LogStore::recent(int maxLines) const {
    QMutexLocker lock(&m_mutex);
    return m_lines.mid(qMax(0, m_lines.size() - maxLines));
}

QString LogStore::joinedText() const {
    QMutexLocker lock(&m_mutex);
    QString out;
    for (const LogLine& line : m_lines) {
        out += QStringLiteral("[%1] [%2] [%3] %4\n")
                   .arg(line.time.toString(u"yyyy-MM-dd hh:mm:ss.zzz"),
                        levelToString(line.level), line.category, line.message);
    }
    return out;
}

void LogStore::clear() {
    QMutexLocker lock(&m_mutex);
    m_lines.clear();
}

void LogStore::installQtMessageHandler() {
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
        LogLevel level = LogLevel::Info;
        switch (type) {
            case QtDebugMsg: level = LogLevel::Debug; break;
            case QtInfoMsg: level = LogLevel::Info; break;
            case QtWarningMsg: level = LogLevel::Warn; break;
            case QtCriticalMsg: level = LogLevel::Error; break;
            case QtFatalMsg: level = LogLevel::Fatal; break;
        }
        const QString category = ctx.category ? QString::fromLatin1(ctx.category)
                                              : QStringLiteral("qt");
        LogStore::instance().append(level, category, msg);
        fprintf(stderr, "%s\n", qPrintable(msg));
    });
}

}  // namespace OpenBlock
