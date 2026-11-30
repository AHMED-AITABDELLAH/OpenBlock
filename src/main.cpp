// main.cpp — application entry point and CLI handling.
#include <QApplication>
#include <QCommandLineParser>

#include "AppConfig.h"
#include "core/Logging.h"
#include "core/Paths.h"

#ifdef OPENBLOCK_WITH_UI
#include "ui/MainWindow.h"
#include <QMainWindow>
#endif

int main(int argc, char* argv[]) {
    // High-DPI defaults are on in Qt 6; keep default rounding.
    QApplication app(argc, argv);
    QApplication::setApplicationName(QString::fromUtf8(OpenBlock::appName()));
    QApplication::setApplicationVersion(QString::fromUtf8(OpenBlock::appVersion()));
    QApplication::setOrganizationName(QStringLiteral("OpenBlock"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("An open-source Minecraft: Java Edition launcher."));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption dirOpt({QStringLiteral("d"), QStringLiteral("dir")},
                              QStringLiteral("Use <directory> as the data directory."),
                              QStringLiteral("directory"));
    QCommandLineOption launchOpt(QStringLiteral("launch"),
                                 QStringLiteral("Launch the instance named <instance>."),
                                 QStringLiteral("instance"));
    QCommandLineOption importOpt(QStringLiteral("import"),
                                 QStringLiteral("Import a modpack/instance from <file>."),
                                 QStringLiteral("file"));
    QCommandLineOption profileOpt(QStringLiteral("profile"),
                                  QStringLiteral("Use the account named <profile> for --launch."),
                                  QStringLiteral("profile"));
    QCommandLineOption offlineOpt(QStringLiteral("offline"),
                                  QStringLiteral("Start in forced offline mode (no network)."));
    parser.addOptions({dirOpt, launchOpt, importOpt, profileOpt, offlineOpt});
    parser.process(app);

    // Logging first (so early messages are captured).
    OpenBlock::LogStore::instance().installQtMessageHandler();

    OpenBlock::Paths::initialize(parser.value(dirOpt));
    {
        const QStringList errors = OpenBlock::Paths::validateLayout();
        for (const QString& e : errors) qWarning() << e;
    }
    OpenBlock::LogStore::instance().setLogFile(OpenBlock::Paths::logFile());
    OBLOG_INFO("launcher",
               QStringLiteral("%1 %2 starting (root=%3)")
                   .arg(QString::fromUtf8(OpenBlock::appName()),
                        QString::fromUtf8(OpenBlock::appVersion()), OpenBlock::Paths::root()));

#ifdef OPENBLOCK_WITH_UI
    OpenBlock::MainWindow win;
    win.setStartupActions(parser.value(launchOpt), parser.value(profileOpt),
                          parser.value(importOpt), parser.isSet(offlineOpt));
    win.show();
    const int code = app.exec();
    OBLOG_INFO("launcher", QStringLiteral("Shutting down (exit code %1)").arg(code));
    return code;
#else
    qWarning() << "Built without UI; nothing to do.";
    return 0;
#endif
}
