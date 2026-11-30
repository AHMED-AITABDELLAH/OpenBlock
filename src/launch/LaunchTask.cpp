// launch/LaunchTask.cpp
#include "LaunchTask.h"

#include "../core/FileSystem.h"
#include "../core/Logging.h"
#include "../core/Paths.h"
#include "../core/Settings.h"
#include "../java/Java.h"
#include "../minecraft/GameDownloader.h"
#include "../minecraft/Manifest.h"
#include "../core/Json.h"
#include "../net/Net.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QTimer>

namespace OpenBlock::Launch {

using namespace OpenBlock::Minecraft;

namespace {
#ifdef Q_OS_WIN
constexpr const char* kOsName = "windows";
#elif defined(Q_OS_MACOS)
constexpr const char* kOsName = "osx";
#else
constexpr const char* kOsName = "linux";
#endif
}  // namespace

int extractNativesForProfile(const ResolvedProfile& profile, const QString& librariesDir,
                             const QString& nativesDir, const QString& osName, QString* error) {
    // Clean per launch.
    FS::removeDirectoryRecursive(nativesDir);
    FS::ensureDirectoryExists(nativesDir);
    int extracted = 0;
    for (const Library& lib : profile.applicableLibraries(RuleContext::current())) {
        const QString classifier = lib.nativesClassifier(osName);
        if (classifier.isEmpty()) continue;  // modern natives ride the classpath
        QString rel = lib.coords.path();
        rel.replace(QStringLiteral(".jar"), QStringLiteral("-%1.jar").arg(classifier));
        const QString jarPath = librariesDir + u'/' + rel;
        if (!FS::isFile(jarPath)) {
            if (error) *error = QStringLiteral("Natives jar missing: %1").arg(rel);
            return -1;
        }
        const QStringList entries = FS::listZipEntries(jarPath);
        for (const QString& entry : entries) {
            // Exclusions: META-INF/*, directories, .sha1 files (vanilla semantics).
            if (entry.startsWith(QStringLiteral("META-INF/"))) continue;
            if (entry.endsWith(u'/')) continue;
            const QString target = nativesDir + u'/' + entry;
            if (!FS::extractZipEntry(jarPath, entry, target, error)) return -1;
            ++extracted;
        }
    }
    return extracted;
}

LaunchTask::LaunchTask(const Instance& instance, const Options& options, QObject* parent)
    : Task(parent), m_instance(std::make_unique<Minecraft::Instance>(instance.folderPath())),
      m_options(options) {
    setStatusText(QStringLiteral("Launching %1").arg(m_instance->name()));
    connect(this, &Task::logLine, this, [this](const QString& line) {
        Q_EMIT gameOutput(line);
    });
}

LaunchTask::~LaunchTask() {
    if (m_process) {
        m_process->disconnect(this);
        if (m_process->state() != QProcess::NotRunning) m_process->kill();
        m_process->deleteLater();
    }
}

void LaunchTask::setStep(LaunchStep s) {
    m_step = s;
    Q_EMIT stepChanged(s);
}

void LaunchTask::start() {
    if (state() != TaskState::Created) return;
    m_state = TaskState::Running;
    Q_EMIT started();
    runPreflight();
}

void LaunchTask::abort() {
    Task::abort();
    killGame();
    if (state() == TaskState::Running) fail(QStringLiteral("Aborted"));
}

void LaunchTask::killGame() {
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(5000);
    }
}

bool LaunchTask::isGameRunning() const {
    return m_process && m_process->state() == QProcess::Running;
}

bool LaunchTask::checkJava(QString* javaPath, QString* error) {
    // Java path resolution order: instance setting -> global setting -> runtime dir
    // for the required major -> discovery.
    const int requiredMajor =
        m_profile.javaMajor > 0 ? m_profile.javaMajor : Java::JavaCompat::requiredMajor(m_instance->id());
    QString candidate = m_instance->settings()->getString(
        QStringLiteral("minecraft/java/path"),
        Minecraft::AppSettings()
            ? Minecraft::AppSettings()->getString(QStringLiteral("minecraft/java/path"))
            : QString());
    if (candidate.isEmpty()) {
        // Launcher-owned runtime?
        const Java::RuntimeManager::RuntimeInfo rt = Java::RuntimeManager::runtimeInfo(requiredMajor);
        if (rt.installed) candidate = rt.javaPath;
    }
    if (candidate.isEmpty()) {
        // Discovery: pick the best matching install.
        const QList<Java::JavaInstall> found = Java::JavaDiscovery::scanAll();
        for (const Java::JavaInstall& inst : found) {
            if (inst.major == requiredMajor) {
                candidate = inst.path;
                break;
            }
        }
        if (candidate.isEmpty() && !found.isEmpty()) candidate = found.first().path;
    }
    if (candidate.isEmpty()) {
        *error = QStringLiteral("No Java %1 installation found — install one or enable "
                                "automatic runtime download in Settings")
                     .arg(requiredMajor);
        return false;
    }
    const Java::JavaChecker::Result check = Java::JavaChecker::check(candidate);
    if (!check.ok) {
        *error = QStringLiteral("Java at %1 is broken: %2").arg(candidate, check.errorText);
        return false;
    }
    const Java::JavaCompat::Verdict v =
        Java::JavaCompat::verdict(check.install, requiredMajor);
    if (v == Java::JavaCompat::Verdict::TooOld) {
        *error = Java::JavaCompat::verdictMessage(v, check.install, requiredMajor);
        return false;
    }
    if (v == Java::JavaCompat::Verdict::TooNew || !check.install.is64Bit) {
        emitLog(Java::JavaCompat::verdictMessage(v, check.install, requiredMajor));
    }
    *javaPath = check.install.path;
    return true;
}

void LaunchTask::runPreflight() {
    setStep(LaunchStep::Preflight);
    setStatusText(QStringLiteral("Preflight checks"));

    // Resolve the profile (base JSON must be cached).
    QStringList warnings;
    QString err;
    const auto profile = m_instance->resolveProfile(&warnings, &err);
    if (!profile.has_value()) {
        fail(err);
        return;
    }
    m_profile = *profile;
    for (const QString& w : warnings) emitLog(QStringLiteral("[preflight] warning: %1").arg(w));

    // Java.
    QString javaPath, javaError;
    if (!checkJava(&javaPath, &javaError)) {
        fail(javaError);
        return;
    }
    m_javaPath = javaPath;

    // Disk space (client jar + libraries could need a few hundred MB).
    if (!GameDownloader::checkDiskSpace(Paths::root(), 300LL * 1024 * 1024, &err)) {
        emitLog(QStringLiteral("[preflight] %1").arg(err));
    }

    // Version type from the (cached) manifest: release/snapshot/etc.
    m_versionType = QStringLiteral("release");
    {
        const auto versions = Minecraft::MojangManifest::load(false);
        for (const auto& v : versions) {
            if (v.id == m_instance->id()) {
                m_versionType = v.type;
                break;
            }
        }
    }

    // Files present? When offline mode is forced, missing files = failure.
    DownloadContext ctx;
    ctx.librariesDir = Paths::librariesDir();
    ctx.objectsDir = Paths::assetObjectsDir();
    ctx.indexesDir = Paths::assetIndexesDir();
    ctx.clientJarPath = m_instance->clientJarPath();
    ctx.metaCacheDir = Paths::metaCacheDir();
    ctx.rules = RuleContext::current();

    const QList<GameDownloader::MissingFile> missing = GameDownloader::missingFiles(m_profile, ctx);
    if (!missing.isEmpty()) {
        if (m_options.offlineMode || Net::NetJob::isForcedOffline()) {
            fail(QStringLiteral("Offline mode: %1 required file(s) missing (e.g. %2). "
                                "Connect to the internet once or import an instance bundle.")
                     .arg(missing.size())
                     .arg(QFileInfo(missing.first().destPath).fileName()));
            return;
        }
        emitLog(QStringLiteral("[preflight] %1 files need downloading").arg(missing.size()));
    }

    runUpdate();
}

void LaunchTask::runUpdate() {
    setStep(LaunchStep::Update);
    DownloadContext ctx;
    ctx.librariesDir = Paths::librariesDir();
    ctx.objectsDir = Paths::assetObjectsDir();
    ctx.indexesDir = Paths::assetIndexesDir();
    ctx.clientJarPath = m_instance->clientJarPath();
    ctx.metaCacheDir = Paths::metaCacheDir();
    ctx.rules = RuleContext::current();

    DownloadSummary summary;
    TaskPtr download = GameDownloader::task(m_profile, ctx, &summary);
    if (download && download->totalProgress() >= 0) {
        TaskManager::instance().addTask(download, QStringLiteral("Update %1").arg(m_instance->name()));
    }
    connect(download.get(), &Task::finished, this, [this](bool ok, const QString& reason) {
        if (!ok && !reason.isEmpty()) {
            // Offline degradation: if files exist locally we may still launch.
            emitLog(QStringLiteral("[update] finished with error: %1").arg(reason));
        }
        extractNatives();
    });
    connect(download.get(), &Task::progressChanged, this,
            [this](qint64 cur, qint64 tot) { setProgress(cur, tot > 0 ? tot : 1); });
    download->start();
}

void LaunchTask::extractNatives() {
    if (isAborted()) {
        fail(QStringLiteral("Aborted"));
        return;
    }
    setStep(LaunchStep::Natives);
    QString err;
    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss"));
    m_nativesDir = m_instance->nativesDir();
    const int extracted = extractNativesForProfile(m_profile, Paths::librariesDir(), m_nativesDir,
                                                   QString::fromUtf8(kOsName), &err);
    if (extracted < 0) {
        emitLog(QStringLiteral("[natives] error: %1").arg(err));
    } else if (extracted > 0) {
        emitLog(QStringLiteral("[natives] extracted %1 files").arg(extracted));
    }
    startGame();
}

void LaunchTask::startGame() {
    setStep(LaunchStep::Launch);
    // Detect virtual assets from the downloaded index.
    {
        const QString idxPath =
            Paths::assetIndexesDir() + u'/' + m_profile.assetsId + QStringLiteral(".json");
        const QJsonObject idxObj = Json::parseObject(FS::readBinaryFile(idxPath));
        m_assetsAreVirtual = Json::getBool(idxObj, "virtual") ||
                             Json::getBool(idxObj, "map_to_resources");
    }

    // Quick Play JSON (1.20+).
    Launch::LaunchPlaceholders ph;
    ph.authPlayerName = m_options.session.username;
    ph.authUuid = m_options.session.uuid;
    ph.authAccessToken = m_options.session.accessToken;
    ph.userType = m_options.session.userType;
    ph.versionName = m_instance->id();
    ph.versionType = m_versionType.isEmpty() ? QStringLiteral("release") : m_versionType;
    ph.assetsIndexName = m_profile.assetsId;
    ph.gameDirectory = m_instance->minecraftDir();
    // Virtual/legacy assets live in assets/virtual/<id>; modern assets root is the
    // directory that CONTAINS objects/ (vanilla launcher convention).
    ph.assetsDirectory = m_profile.assetsId.isEmpty()
                             ? Paths::cacheDir()
                             : Paths::assetVirtualDir() + u'/' + m_profile.assetsId;
    if (!m_assetsAreVirtual) ph.assetsDirectory = Paths::cacheDir();
    ph.clientJarOverride = m_instance->clientJarPath();
    ph.demoMode = m_options.demoMode;
    ph.quickPlayWorld = m_options.quickPlayWorld;
    ph.quickPlayServer = m_options.quickPlayServer;
    ph.quickPlayPort = m_options.quickPlayPort;
    if (!m_options.quickPlayWorld.isEmpty() || !m_options.quickPlayServer.isEmpty()) {
        FS::atomicWrite(ph.gameDirectory + QStringLiteral("/quickPlayPath.json"),
                        CommandBuilder::quickPlayJson(ph));
    }

    // JVM options from settings (instance overrides global).
    JvmOptions opts;
    opts.javaPath = m_javaPath;
    opts.minMemoryMiB = m_instance->settings()->getInt(QStringLiteral("minecraft/ram/min"), 512);
    opts.maxMemoryMiB = m_instance->settings()->getInt(QStringLiteral("minecraft/ram/max"), 2048);
    opts.extraJvmArgs =
        m_instance->settings()->getStringList(QStringLiteral("minecraft/jvmArgs"));
    opts.wrapperCommand =
        m_instance->settings()->getString(QStringLiteral("minecraft/wrapperCommand"));
    ph.customResolution =
        m_instance->settings()->getBool(QStringLiteral("minecraft/customResolution"));
    ph.resolutionWidth =
        m_instance->settings()->getInt(QStringLiteral("minecraft/width"), 854);
    ph.resolutionHeight =
        m_instance->settings()->getInt(QStringLiteral("minecraft/height"), 480);

    // Logging config file path (cached under meta cache).
    const QString logConfigPath =
        Paths::metaCacheDir() + QStringLiteral("/log-configs/") + m_profile.loggingFileId;

    const BuildResult built =
        CommandBuilder::build(m_profile, opts, ph, m_nativesDir, Paths::librariesDir(),
                              logConfigPath);
    if (!built.ok()) {
        fail(built.error);
        return;
    }
    emitLog(QStringLiteral("[launch] %1").arg(built.commandLine.join(u' ')));

    m_process = new QProcess(this);
    m_process->setProgram(built.commandLine.first());
    m_process->setArguments(built.commandLine.mid(1));
    m_process->setWorkingDirectory(built.workingDirectory);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &LaunchTask::onProcessOutput);
    connect(m_process, &QProcess::started, this, [this] {
        m_pid = m_process->processId();
        m_startTime = QDateTime::currentDateTime();
        setStep(LaunchStep::Running);
        emitLog(QStringLiteral("[launch] game started (pid %1)").arg(m_pid));
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        emitLog(QStringLiteral("[launch] process error: %1").arg(int(e)));
    });
    connect(m_process, &QProcess::finished, this, &LaunchTask::onProcessFinished);
    m_process->start();
    if (!m_process->waitForStarted(10000)) {
        fail(QStringLiteral("Failed to start the game process: %1")
                 .arg(m_process->errorString()));
    }
}

void LaunchTask::onProcessOutput() {
    if (!m_process) return;
    const QByteArray chunk = m_process->readAllStandardOutput();
    const QStringList lines = QString::fromUtf8(chunk).split(u'\n', Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        emitLog(line);
    }
}

void LaunchTask::onProcessFinished(int exitCode, QProcess::ExitStatus status) {
    // Record play time.
    if (m_startTime.isValid()) {
        const qint64 seconds = m_startTime.secsTo(QDateTime::currentDateTime());
        if (seconds > 0) {
            m_instance->addPlayTime(seconds);
            m_instance->saveMetadata();
            Q_EMIT playTimeRecorded(m_instance->folderPath(), seconds);
        }
    }
    const QString tail = QStringLiteral("[launch] game exited (code %1, %2)")
                             .arg(exitCode)
                             .arg(status == QProcess::CrashExit ? QStringLiteral("crashed")
                                                                : QStringLiteral("normal"));
    emitLog(tail);
    Q_EMIT gameExited(exitCode, status);
    if (status == QProcess::CrashExit) {
        // Crash analysis happens in the UI layer (crash/ module reads the logs).
        fail(QStringLiteral("Game crashed (exit code %1)").arg(exitCode));
    } else {
        succeed();
    }
}

}  // namespace OpenBlock::Launch

// moc: keep Q_OBJECT signals linked
#include "LaunchTask.moc"
