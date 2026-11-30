// launch/LaunchTask.h — the full launch pipeline: preflight → update → natives →
// process, with console output, kill support and play-time tracking.
#pragma once

#include "../accounts/Account.h"
#include "../core/Task.h"
#include "../minecraft/GameDownloader.h"
#include "../minecraft/Instance.h"
#include "CommandBuilder.h"

#include <QProcess>
#include <QTimer>
#include <memory>

namespace OpenBlock::Launch {

enum class LaunchStep { Preflight, Update, Natives, Launch, Running, Done, Failed };

/// One launch of one instance. Created by the UI; TaskManager-visible.
class LaunchTask : public Task {
    Q_OBJECT
   public:
    struct Options {
        QString instancePath;
        QString username;         // offline or online display name
        Accounts::AuthSession session;
        // Console / window behaviour
        bool showConsoleOnStart = true;
        bool minimizeOnLaunch = true;
        bool closeLauncherOnLaunch = false;
        // Quick play
        QString quickPlayWorld;
        QString quickPlayServer;
        QString quickPlayPort;
        bool demoMode = false;
        bool offlineMode = false;  // block network (files must already exist)
    };

    LaunchTask(const Minecraft::Instance& instance, const Options& options,
               QObject* parent = nullptr);
    ~LaunchTask() override;

    void start() override;
    void abort() override;
    void killGame();
    bool isGameRunning() const;

    LaunchStep step() const { return m_step; }
    qint64 pid() const { return m_pid; }

   Q_SIGNALS:
    void gameOutput(const QString& line);
    void gameExited(int exitCode, QProcess::ExitStatus status);
    void stepChanged(OpenBlock::Launch::LaunchStep step);
    void playTimeRecorded(const QString& instancePath, qint64 seconds);

   protected:
    bool useThreadPool() const override { return false; }

   private:
    void setStep(LaunchStep s);
    void runPreflight();
    void runUpdate();
    void extractNatives();
    void startGame();
    void onProcessOutput();
    void onProcessFinished(int exitCode, QProcess::ExitStatus status);
    bool checkJava(QString* javaPath, QString* error);

    std::unique_ptr<Minecraft::Instance> m_instance;
    Options m_options;
    LaunchStep m_step = LaunchStep::Preflight;
    QProcess* m_process = nullptr;
    qint64 m_pid = 0;
    QString m_javaPath;
    Minecraft::ResolvedProfile m_profile;
    QString m_nativesDir;
    bool m_assetsAreVirtual = false;
    QString m_versionType;
    QDateTime m_startTime;
    qint64 m_lastPlayRecorded = 0;
    bool m_updateTaskRunning = false;
};

/// Extract natives jars from the profile's libraries into `nativesDir`
/// (wipes it first — cleaned per launch). Returns count of extracted files.
int extractNativesForProfile(const Minecraft::ResolvedProfile& profile,
                             const QString& librariesDir, const QString& nativesDir,
                             const QString& osName, QString* error = nullptr);

}  // namespace OpenBlock::Launch
