#include "qtmusic.h"
#include "library_core/librarycore.h"
#include "lan_connection/lanconnectionservice.h"
#include "lan_connection/lancredentialstore.h"
#include "lan_connection/lanlibraryruntime.h"
#include "interface/ILanConnectionService.h"
#include "runtimeconfig.h"
#include "mediametadatareader.h"
#include "themehelper.h"
#include "user_data/userdatabootstrap.h"
#include "user_data/userdataruntimecontext.h"
#include "startup/startupsplash.h"
#include "vlcruntime.h"

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QSharedMemory>
#include <QMessageBox>
#include <QStandardPaths>
#include <QtGlobal>
#include <QFile>
#include <QTextStream>
#include <QDateTime>

#include <memory>
#if __has_include("m_mylog.h")
//#include "m_mylog.h"
#define QtMusic_HAS_MYLOG 0
#else
#define QtMusic_HAS_MYLOG 0
#endif

#ifdef _WIN32
#include <windows.h>
#endif

namespace {
#if QtMusic_HAS_MYLOG
void QtToMyLogHandler(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
    Q_UNUSED(context);

    auto logger = mylog::getLogger("QtMusic_client");
    if (!logger)
    {
        logger = mylog::rootLogger();
        if (!logger)
        {
            return;
        }
    }

    const QByteArray utf8 = msg.toUtf8();
    const char* text = utf8.constData();

    switch (type)
    {
    case QtDebugMsg:
        LOG_DEBUG(logger, "%s", text);
        break;
    case QtInfoMsg:
        LOG_INFO(logger, "%s", text);
        break;
    case QtWarningMsg:
        LOG_WARN(logger, "%s", text);
        break;
    case QtCriticalMsg:
        LOG_ERROR(logger, "%s", text);
        break;
    case QtFatalMsg:
        LOG_FATAL(logger, "%s", text);
        abort();
    }
}
#endif

#if QtMusic_HAS_MYLOG
mylog::Logger::ptr InitClientLogger()
{
    auto logger = mylog::getLogger("QtMusic_client");
    if (logger)
    {
        return logger;
    }

    mylog::GlobalLoggerBuilder builder;
    builder.buildLoggerName("QtMusic_client");
    builder.buildLoggerType(mylog::Logger::Type::LOGGER_ASYNC);
    builder.buildLoggerLevel(mylog::LogLevel::value::INFO);
    builder.buildFormatter("%d{%Y-%m-%d %H:%M:%S} %p %c %f:%l %m%n");
    builder.buildSink<mylog::RollSink>("logs/QtMusic_", 10 * 1024 * 1024);
    return builder.build();
}
#endif

} // namespace

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    QtMusicRuntime::loadRuntimeConfig();
    QtMusicTheme::applyTheme(a, QtMusicTheme::loadTheme());

    // early startup trace for crash diagnosis
    const QString appDirEarly = QCoreApplication::applicationDirPath();
    const QString tracePath = QDir(appDirEarly).filePath("startup_trace.txt");
    static QString g_startupLogPath = tracePath;

    auto writeTrace = [&](const QString& s){
        QFile f(g_startupLogPath);
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << QDateTime::currentDateTime().toString(Qt::ISODate) << " - " << s << "\n";
            ts.flush();
            f.close();
        }
    };

    writeTrace("after applyTheme");

    // install simple Qt message handler to capture qDebug/qWarning into trace
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& ctx, const QString& msg){
        Q_UNUSED(ctx);
        QFile f(g_startupLogPath);
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            QString t;
            switch (type) {
            case QtDebugMsg: t = "DEBUG"; break;
            case QtInfoMsg: t = "INFO"; break;
            case QtWarningMsg: t = "WARN"; break;
            case QtCriticalMsg: t = "CRIT"; break;
            case QtFatalMsg: t = "FATAL"; break;
            }
            ts << QDateTime::currentDateTime().toString(Qt::ISODate) << " [" << t << "] " << msg << "\n";
            ts.flush();
            f.close();
        }
    });


    // Packaged ZIP keeps VLC plugins at the package root, while running from the
    // build tree may keep them next to the executable. Probe both locations.
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString candidatePaths[] = {
        QDir(appDir).filePath("plugins"),
        QDir(appDir).filePath("../plugins")
    };
    for (const QString& candidate : candidatePaths)
    {
        if (QDir(candidate).exists())
        {
            qputenv("VLC_PLUGIN_PATH", candidate.toUtf8());
            qInfo() << "VLC plugin path set to" << candidate;
            break;
        }
    }

#if QtMusic_HAS_MYLOG
    mylog::Logger::ptr logger;
    if (qEnvironmentVariableIsSet("QtMusic_DISABLE_MYLOG")) {
        writeTrace("MyLog disabled via QtMusic_DISABLE_MYLOG");
    } else {
        // attempt to initialize MyLog; guard against possible faulty library behavior
        try {
            logger = InitClientLogger();
            qInstallMessageHandler(QtToMyLogHandler);
            if (logger)
            {
                LOG_INFO(logger, "QtMusic client booting");
            } else {
                writeTrace("InitClientLogger returned null logger");
            }
        } catch (...) {
            writeTrace("Exception during InitClientLogger()");
            logger.reset();
        }
    }
#endif

    QSharedMemory sharedMemoty("QtMusic");

    if(sharedMemoty.attach())
    {
#if QtMusic_HAS_MYLOG
        if (logger)
        {
            LOG_WARN(logger, "QtMusic already running, startup aborted");
        }
#endif
        QMessageBox::information(nullptr, "QtMusic提示", "QtMusic已经在运行...");
        return 0;
    }

    sharedMemoty.create(1);

    StartupSplash splash;
    splash.show();
    splash.setBusyStage(QStringLiteral("正在准备播放组件"),
        QStringLiteral("首次启动需要初始化解码组件，请稍候。"));
    bool playbackReady = false;
    const QString playbackError = splash.runBackgroundTask([&]() {
        playbackReady = qtMusicVlcInstance() != nullptr;
    });
    if (!playbackReady || !playbackError.isEmpty())
        qWarning() << "Playback warmup unavailable:" << playbackError;
    writeTrace("after background VLC warmup");
    splash.setStage(30, QStringLiteral("正在准备用户数据"));

    UserDataBootstrap userDataBootstrap;
    UserDataBootstrapOptions userDataOptions;
    userDataOptions.applicationDirectory = QCoreApplication::applicationDirPath();
    userDataOptions.workingDirectory = QDir::currentPath();
    userDataOptions.arguments = QCoreApplication::arguments();
    userDataOptions.standardDataRoot = QStandardPaths::writableLocation(
        QStandardPaths::AppLocalDataLocation);

    UserDataBootstrapResult userDataResult;
    const QString bootstrapError = splash.runBackgroundTask([&]() {
        userDataResult = userDataBootstrap.prepare(userDataOptions);
    });
    if (!bootstrapError.isEmpty())
    {
        userDataResult.status = UserDataBootstrapStatus::Fatal;
        userDataResult.message = bootstrapError;
    }
    if (userDataResult.status == UserDataBootstrapStatus::InUse
        || userDataResult.status == UserDataBootstrapStatus::Fatal)
    {
        splash.hide();
        QMessageBox::critical(nullptr,
                              QStringLiteral("QtMusic 数据安全"),
                              userDataResult.message);
        return 2;
    }

    bool readOnlyRecovery =
        userDataResult.status == UserDataBootstrapStatus::ReadOnlyRecovery;
    UserDataRuntimeContext::install(
        userDataResult.paths,
        readOnlyRecovery ? UserDataAccessMode::ReadOnlyRecovery
                         : UserDataAccessMode::ReadWrite);
    if (readOnlyRecovery)
    {
        QMessageBox::warning(&splash,
                             QStringLiteral("QtMusic 只读恢复模式"),
                             userDataResult.message);
    }

    LibraryCore libraryCore;
    LibraryCore* activeLibraryCore = nullptr;
    splash.setStage(48, QStringLiteral("正在打开音乐库"),
        QStringLiteral("正在检查本地曲库，保留你的歌单与收藏。"));
    if (!readOnlyRecovery)
    {
        LibraryOpenOptions libraryOptions;
        libraryOptions.databasePath = QDir(userDataResult.paths.databaseDirectory)
            .filePath(QStringLiteral("library.db"));
        libraryOptions.roots = LibraryCore::defaultRoots(
            QCoreApplication::applicationDirPath());
        libraryOptions.legacyDatabasePaths = {
            QDir(userDataResult.paths.databaseDirectory)
                .filePath(QStringLiteral("QtMusic.db")),
            QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("QtMusic.db")),
            QDir(QDir::currentPath()).filePath(QStringLiteral("QtMusic.db"))
        };
        libraryOptions.legacyPlaylistDatabasePaths = {
            QDir(userDataResult.paths.databaseDirectory)
                .filePath(QStringLiteral("playlist_module.db")),
            QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("playlist_module.db")),
            QDir(QDir::currentPath()).filePath(QStringLiteral("playlist_module.db"))
        };
        libraryOptions.metadataReader = [](const QUrl& url) {
            const MediaMetadata source = MediaMetadataReader::read(url, 3000);
            LibraryMediaMetadata metadata;
            metadata.title = source.title;
            metadata.artist = source.artist;
            metadata.album = source.album;
            metadata.durationMs = source.durationMs;
            return metadata;
        };

        LibraryOpenResult libraryResult;
        const QString libraryError = splash.runBackgroundTask([&]() {
            libraryResult = libraryCore.open(libraryOptions);
        });
        if (!libraryError.isEmpty())
        {
            libraryResult.status = LibraryOpenStatus::Failed;
            libraryResult.message = libraryError;
        }
        if (libraryResult.isReady())
        {
            activeLibraryCore = &libraryCore;
        }
        else
        {
            UserDataRuntimeContext::install(
                userDataResult.paths,
                UserDataAccessMode::ReadOnlyRecovery);
            QMessageBox::warning(
                &splash,
                QStringLiteral("QtMusic 曲库只读恢复"),
                QStringLiteral("新曲库无法安全打开，客户端已停止所有曲库写入。\n%1")
                    .arg(libraryResult.message));
        }
    }

    splash.setStage(68, QStringLiteral("正在准备音乐服务"));
    std::unique_ptr<LanConnectionService> lanConnection;
    std::unique_ptr<DisabledLanConnectionService> disabledLanConnection;
    ILanConnectionService* activeLanConnection = nullptr;
    if (QtMusicRuntime::lanFeaturesEnabled() && activeLibraryCore)
    {
        std::unique_ptr<ILanCredentialStore> credentialStore;
#ifdef Q_OS_WIN
        credentialStore = std::make_unique<DpapiLanCredentialStore>(
            QDir(userDataResult.paths.root)
                .filePath(QStringLiteral("credentials/lan")));
#else
        credentialStore = std::make_unique<EphemeralLanCredentialStore>();
#endif
        lanConnection = std::make_unique<LanConnectionService>(
            std::move(credentialStore),
            QtMusicRuntime::lanProtocolVersion());
        activeLanConnection = lanConnection.get();
    }
    else
    {
        disabledLanConnection =
            std::make_unique<DisabledLanConnectionService>();
        activeLanConnection = disabledLanConnection.get();
    }

    LanLibraryRuntime lanLibraryRuntime(
        activeLanConnection,
        activeLibraryCore,
        QtMusicRuntime::lanPreferredQualityProfile(),
        [](const QString& profile) {
        return QtMusicRuntime::setLanPreferredQualityProfile(profile);
    });
    const QString manualLanAddress =
        QtMusicRuntime::lanManualAddress();
    if (!manualLanAddress.isEmpty())
    {
        lanLibraryRuntime.addManualAddress(manualLanAddress);
    }

    QtMusic w(activeLibraryCore,
              activeLanConnection,
              &lanLibraryRuntime,
              nullptr,
              [&splash](int progress, const QString& status) {
                  splash.setStage(progress, status);
              });
    splash.complete(&w);

#if QtMusic_HAS_MYLOG
    if (logger)
    {
        LOG_INFO(logger, "QtMusic main window shown");
    }
#endif

    return a.exec();
}
