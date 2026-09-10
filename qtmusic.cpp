#include "qtmusic.h"
#include "qtmusicshell.h"
#include "qtmusic_helpers.h"
#include "btform.h"
#include "interface/IPluginWidget.h"
#include "interface/PluginEvents.h"
#include "plugincore.h"
#include "plugincontrolpage.h"
#include "pluginmanager.h"
#include "playlistpluginmessages.h"
#include "pluginwidgethost.h"
#include "usersessionservice.h"
#include "downloadruntime.h"
#include "hostmediaactionsadapter.h"
#include "audio_analysis/audioanalysisruntime.h"
#include "audio_output/audiooutputcontroller.h"
#include "interface/PluginCapabilities.h"
#include "interface/ILanConnectionService.h"
#include "interface/ILanLibraryService.h"
#include "library_core/librarycore.h"
#include "library_core/libraryscancontroller.h"
#include "library_core/libraryplaylistbridge.h"
#include "library_core/libraryuserdatacoordinator.h"
#include "account_sync/accountcredentialstore.h"
#include "account_sync/accountsessionruntime.h"
#include "account_sync/userdatasyncruntime.h"
#include "account_sync/serveradministrationruntime.h"
#include "account_sync/musicuploadruntime.h"
#include "task_core/usertaskruntime.h"
#include "user_data/userdataruntimecontext.h"

#include "themehelper.h"
#include "themeruntime.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QIcon>
#include <QJsonArray>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QThread>
#include <QVBoxLayout>
#include <QVariantList>

#include <cstdlib>
#include <ctime>
#include <memory>

using namespace QtMusicInternal;

QtMusic::QtMusic(
    LibraryCore* libraryCore,
    ILanConnectionService* lanConnectionService,
    ILanLibraryService* lanLibraryService,
    QWidget* parent)
    : QWidget(parent)
    , libraryCore(libraryCore)
    , libraryUserDataCoordinator(nullptr)
    , accountSessionRuntime(nullptr)
    , userDataSyncRuntime(nullptr)
    , serverAdministrationRuntime(nullptr)
    , musicUploadRuntime(nullptr)
    , userTaskRuntime(nullptr)
    , lanConnectionService(lanConnectionService)
    , lanLibraryService(lanLibraryService)
    , playlistLibraryBridge(nullptr)
    , libraryScanController(nullptr)
    , switchToLocalAfterScan(false)
    , ui(new QtMusicShell(this))
    , playbackCoordinator(nullptr)
    , immersivePlaybackPage(nullptr)
    , audioAnalysisRuntime(nullptr)
    , downloadRuntime(new DownloadRuntime(this))
    , hostMediaActions(nullptr)
    , audioOutputController(nullptr)
    , audioOutputBackend(nullptr)
    , audioOutputSessionSwitcher(nullptr)
    , audioOutputHotplugMonitor(nullptr)
#ifdef HAVE_WEBSOCKETS
    , wsClient(nullptr)
#endif
    , mediaBaseUrl(buildMediaBaseUrl().toString())
    , authPage(nullptr)
    , authTabs(nullptr)
    , loginUsernameEdit(nullptr)
    , loginPasswordEdit(nullptr)
    , loginRememberCheck(nullptr)
    , registerUsernameEdit(nullptr)
    , registerPasswordEdit(nullptr)
    , registerConfirmPasswordEdit(nullptr)
    , registerNicknameEdit(nullptr)
    , registerEmailEdit(nullptr)
    , registerPhoneEdit(nullptr)
    , authStatusLabel(nullptr)
    , userSessionService(nullptr)
    , authMode(true)
    , trayIcon(nullptr)
    , trayMenu(nullptr)
    , downloadPage(nullptr)
    , pageBeforeDownload(nullptr)
    , downloadEntryButton(nullptr)
    , pluginControlPage(nullptr)
    , pageBeforeModule(nullptr)
    , corePluginAdapter(nullptr)
    , pluginSystem(nullptr)
    , pluginWidgetHost(nullptr)
{
    writeStartupTrace("QtMusic ctor start");
    ui->setupUi(this);
    writeStartupTrace("after setupUi");
    qDebug() << "媒体服务 base URL:" << mediaBaseUrl;
    writeStartupTrace("after qDebug mediaBaseUrl");

    initUi();
    writeStartupTrace("after initUi");
    initAuthPage();
    writeStartupTrace("after initAuthPage");

    if (!libraryCore)
    {
        initSqlite();
        writeStartupTrace("after initSqlite recovery");
    }
    if (libraryCore && libraryCore->isReady())
    {
        libraryUserDataCoordinator = new LibraryUserDataCoordinator(
            libraryCore,
            libraryCore->databasePath());
        playlistLibraryBridge = new LibraryPlaylistBridge(
            libraryCore,
            libraryUserDataCoordinator,
            this);
        userTaskRuntime = new UserTaskRuntime(libraryCore, this);
        const QString taskDatabasePath = QDir(
            UserDataRuntimeContext::paths().databaseDirectory)
                .filePath(QStringLiteral("tasks.db"));
        QString taskError;
        if (!userTaskRuntime->open(taskDatabasePath, &taskError))
        {
            qWarning() << "Unable to open persistent task runtime:" << taskError;
            userTaskRuntime->deleteLater();
            userTaskRuntime = nullptr;
        }
    }
    if (userTaskRuntime)
    {
        libraryScanController = new LibraryScanController(userTaskRuntime, this);
        connect(
            libraryScanController,
            &LibraryScanController::scanFinished,
            this,
            [this](const QList<LibraryReconcileResult>&) {
                reloadLibraryProjections();
                if (switchToLocalAfterScan)
                {
                    switchToLocalAfterScan = false;
                    ui->stackedWidget->setCurrentWidget(ui->localPage);
                    currentPage = ui->localPage;
                    updateBtformAnimal();
                }
            });
        connect(
            libraryScanController,
            &LibraryScanController::scanFailed,
            this,
            [](const QString& message) {
                qWarning() << "Library scan completed with errors:" << message;
            });
        connect(
            userTaskRuntime,
            &UserTaskRuntime::importFinished,
            this,
            [this](const QString&,
                   const QStringList& importedPaths,
                   int targetPlaylistId,
                   const QString&) {
                if (importedPaths.isEmpty())
                {
                    return;
                }
                reloadLibraryProjections();
                if (targetPlaylistId > 0 && corePluginAdapter
                    && corePluginAdapter->eventManager())
                {
                    corePluginAdapter->eventManager()->publish(
                        PluginEvents::PlaylistImportedFiles,
                        PlaylistPluginMessages::importedFilesPayload(
                            importedPaths,
                            targetPlaylistId));
                }
            });
    }

    initPlayer();
    writeStartupTrace("after initPlayer");

    downloadRuntime->setPlaybackCoordinator(playbackCoordinator);
    downloadRuntime->setTaskRuntime(userTaskRuntime);
    downloadRuntime->setLanConnectionService(lanConnectionService);

    if (libraryUserDataCoordinator && lanConnectionService)
    {
        std::unique_ptr<IAccountCredentialStore> credentialStore;
#ifdef Q_OS_WIN
        QString persistenceError;
        if (UserDataRuntimeContext::canWrite(&persistenceError))
        {
            const QString credentialDirectory = QDir(
                UserDataRuntimeContext::paths().root)
                .filePath(QStringLiteral("credentials/account"));
            credentialStore = std::make_unique<DpapiAccountCredentialStore>(
                credentialDirectory);
        }
        else
        {
            qWarning() << "Account credentials are session-only:"
                       << persistenceError;
            credentialStore =
                std::make_unique<EphemeralAccountCredentialStore>();
        }
#else
        credentialStore =
            std::make_unique<EphemeralAccountCredentialStore>();
#endif
        accountSessionRuntime = new AccountSessionRuntime(
            lanConnectionService,
            std::move(credentialStore),
            this);
        userDataSyncRuntime = new UserDataSyncRuntime(
            accountSessionRuntime,
            libraryUserDataCoordinator,
            this);
        userDataSyncRuntime->observe(this, [this]() {
            refreshUnreadInboxIndicator();
        });
        refreshUnreadInboxIndicator();
        serverAdministrationRuntime = new ServerAdministrationRuntime(
            lanConnectionService,
            accountSessionRuntime,
            this);
        musicUploadRuntime = new MusicUploadRuntime(
            accountSessionRuntime,
            this);
    }

    hostMediaActions = new HostMediaActionsAdapter(
        playbackCoordinator,
        downloadRuntime,
        libraryUserDataCoordinator,
        this);
    if (serverAdministrationRuntime)
        serverAdministrationRuntime->setMediaActions(hostMediaActions);
    downloadRuntime->setDownloadDirectory(
        localMusicImportDir());
    connect(
        hostMediaActions,
        &HostMediaActionsAdapter::favoriteProjectionChanged,
        this,
        &QtMusic::onHostFavoriteProjectionChanged);
    connect(
        downloadRuntime,
        &DownloadRuntime::presentationRequested,
        this,
        &QtMusic::showDownloadPage);
    connect(
        downloadRuntime,
        &DownloadRuntime::downloadFinished,
        this,
        [this](const QString&) {
        reloadLocalMusicLibrary(false);
    });

    authSession.loadRemembered();
    userSessionService = new UserSessionService(&authSession, this);

    initPluginSystem();
    writeStartupTrace("after initPluginSystem");
    if (qApp)
    {
        QtMusicTheme::applyTheme(*qApp, QtMusicTheme::loadTheme());
        writeStartupTrace("after host theme refresh");
    }

#ifdef HAVE_WEBSOCKETS
    if (networkFeaturesEnabled())
    {
        initWebSocket();
        writeStartupTrace("after initWebSocket");
    }
    else
    {
        writeStartupTrace("network features disabled, skip WebSocket");
    }
#endif

    initMusicList();
    writeStartupTrace("after initMusicList");
    if (libraryScanController)
    {
        libraryScanController->requestFullScan();
    }

    connectSignalAndSlots();
    writeStartupTrace("after connectSignalAndSlots");

    publishUserSessionChanged();

    if (!networkFeaturesEnabled())
    {
        showMainPage();
    }
    else if (authSession.isLoggedIn())
    {
        showMainPage();
    }
    else
    {
        setAuthMode(true);
        ui->stackedWidget->setCurrentWidget(authPage);
    }
}

QtMusic::~QtMusic()
{
    if (libraryScanController)
    {
        libraryScanController->shutdown();
    }
    if (userTaskRuntime)
    {
        userTaskRuntime->shutdown();
    }
    if (audioAnalysisRuntime)
    {
        audioAnalysisRuntime->shutdown();
    }
    if (pluginSystem)
    {
        pluginSystem->unloadAll();
    }
    if (corePluginAdapter)
    {
        corePluginAdapter->unregisterHostCapability(
            PluginCapabilities::PlaylistLibrary);
        corePluginAdapter->unregisterHostCapability(
            PluginCapabilities::AudioOutput);
        corePluginAdapter->unregisterHostCapability(
            PluginCapabilities::LanLibrary);
        corePluginAdapter->unregisterHostCapability(
            PluginCapabilities::UserDataSync);
        corePluginAdapter->unregisterHostCapability(
            PluginCapabilities::AccountSession);
        corePluginAdapter->unregisterHostCapability(
            PluginCapabilities::ServerAdministration);
        corePluginAdapter->unregisterHostCapability(
            PluginCapabilities::MusicUpload);
    }
    if (audioOutputController)
    {
        audioOutputController->shutdown();
    }
    delete userDataSyncRuntime;
    userDataSyncRuntime = nullptr;
    delete serverAdministrationRuntime;
    serverAdministrationRuntime = nullptr;
    delete musicUploadRuntime;
    musicUploadRuntime = nullptr;
    delete accountSessionRuntime;
    accountSessionRuntime = nullptr;
    delete libraryUserDataCoordinator;
    libraryUserDataCoordinator = nullptr;
}

void QtMusic::refreshUnreadInboxIndicator()
{
    if (QThread::currentThread() != thread())
    {
        QMetaObject::invokeMethod(
            this,
            [this]() { refreshUnreadInboxIndicator(); },
            Qt::QueuedConnection);
        return;
    }
    if (ui)
    {
        ui->setUnreadInboxCount(
            userDataSyncRuntime
                ? userDataSyncRuntime->unreadInboxCount()
                : 0);
    }
}

PluginManager* QtMusic::pluginManager() const
{
    return pluginSystem;
}

bool QtMusic::loadPluginManually(const QString& filePath, QString* errorString)
{
    return pluginSystem ? pluginSystem->loadPlugin(filePath, errorString) : false;
}

bool QtMusic::reloadPluginManually(const QString& pluginId, QString* errorString)
{
    return pluginSystem ? pluginSystem->reloadPlugin(pluginId, errorString) : false;
}

void QtMusic::mountPluginWidget(const QString& pluginId)
{
    if (!pluginSystem || !pluginWidgetHost || pluginWidgetHost->contains(pluginId))
    {
        return;
    }

    auto* pluginWidget = pluginSystem->pluginWidget(pluginId);
    if (!pluginWidget)
    {
        return;
    }

    const PluginManager::PluginInfo info = pluginSystem->pluginInfo(pluginId);
    if (pluginWidgetHost->commitGeneration(pluginId, info.activeGeneration,
                                pluginWidget,
                                info.navigationPlacement))
    {
        qInfo() << "插件页面已挂载:" << pluginId << pluginWidget->widgetTitle();
    }
}

void QtMusic::unmountPluginWidget(const QString& pluginId)
{
    if (pluginWidgetHost && pluginWidgetHost->unmount(pluginId))
    {
        qInfo() << "插件页面已移除:" << pluginId;
    }
}

void QtMusic::showPluginWidgetPage(const QString& pluginId)
{
    if (!pluginWidgetHost)
    {
        return;
    }

    if (!pluginWidgetHost->contains(pluginId))
    {
        mountPluginWidget(pluginId);
    }
    if (!pluginWidgetHost->contains(pluginId))
    {
        return;
    }

    const QList<BtForm*> btForms = findChildren<BtForm*>();
    for (BtForm* btForm : btForms)
    {
        btForm->clearBackground();
    }

    pageBeforeModule = currentPage;
    currentPage = nullptr;
    updateBtformAnimal();
    pluginWidgetHost->show(pluginId);
}

void QtMusic::initPluginSystem()
{
    corePluginAdapter = new CorePluginAdapter(this);
    corePluginAdapter->setUserSessionService(userSessionService);
    corePluginAdapter->setHostMediaActions(hostMediaActions);
    if (playlistLibraryBridge)
    {
        corePluginAdapter->registerHostCapability(
            PluginCapabilities::PlaylistLibrary,
            playlistLibraryBridge);
    }
    if (audioOutputController)
    {
        corePluginAdapter->registerHostCapability(
            PluginCapabilities::AudioOutput,
            audioOutputController);
    }
    if (lanLibraryService)
    {
        corePluginAdapter->registerHostCapability(
            PluginCapabilities::LanLibrary,
            dynamic_cast<QObject*>(lanLibraryService));
    }
    if (accountSessionRuntime)
    {
        corePluginAdapter->registerHostCapability(
            PluginCapabilities::AccountSession,
            accountSessionRuntime);
    }
    if (userDataSyncRuntime)
    {
        corePluginAdapter->registerHostCapability(
            PluginCapabilities::UserDataSync,
            userDataSyncRuntime);
    }
    if (serverAdministrationRuntime)
    {
        corePluginAdapter->registerHostCapability(
            PluginCapabilities::ServerAdministration,
            serverAdministrationRuntime);
    }
    if (musicUploadRuntime)
    {
        corePluginAdapter->registerHostCapability(
            PluginCapabilities::MusicUpload,
            musicUploadRuntime);
    }
    if (corePluginAdapter->configManager())
    {
        corePluginAdapter->configManager()->set(
            QStringLiteral("Features/NetworkEnabled"),
            networkFeaturesEnabled());
        corePluginAdapter->configManager()->set(
            QStringLiteral("Network/MediaBaseUrl"),
            mediaBaseUrl);
    }
    if (corePluginAdapter->httpClientManager())
    {
        corePluginAdapter->httpClientManager()->setServerUrl(
            mediaBaseUrl);
        corePluginAdapter->httpClientManager()->setToken(
            authSession.token());
    }
    corePluginAdapter->initialize();
    corePluginAdapter->startPlugin();

    if (corePluginAdapter->eventManager())
    {
        corePluginAdapter->eventManager()->subscribe(
            PluginEvents::PlaylistImportFilesRequested,
            IBaseEventBus::Subscription(this, SLOT(onPlaylistPluginImportRequested(QString,QVariantMap))));
        corePluginAdapter->eventManager()->subscribe(
            PluginEvents::PlaylistPlayRequested,
            IBaseEventBus::Subscription(this, SLOT(onPlaylistPluginPlayRequested(QString,QVariantMap))));
        corePluginAdapter->eventManager()->subscribe(
            PluginEvents::PluginWidgetCloseRequested,
            IBaseEventBus::Subscription(this, SLOT(onPluginWidgetCloseRequested(QString,QVariantMap))));
        corePluginAdapter->eventManager()->subscribe(
            PluginEvents::PluginWidgetOpenRequested,
            IBaseEventBus::Subscription(this, SLOT(onPluginWidgetOpenRequested(QString,QVariantMap))));
        corePluginAdapter->eventManager()->subscribe(
            PluginEvents::OnlineSearchAccepted,
            IBaseEventBus::Subscription(this, SLOT(onOnlineSearchAccepted(QString,QVariantMap))));
    }

    pluginSystem = new PluginManager(this);
    pluginSystem->setWidgetHost(pluginWidgetHost);
    pluginSystem->setCorePlugin(corePluginAdapter);
    pluginSystem->setAutoLoadEnabled(true);
    pluginSystem->setHotReloadEnabled(true);

    const QString appDir = QCoreApplication::applicationDirPath();
    const QString currentDir = QDir::currentPath();
    const QStringList pluginDirs = {
        QDir(currentDir).filePath(QStringLiteral("app_plugins")),
        QDir(appDir).filePath(QStringLiteral("app_plugins")),
        QDir(appDir).filePath(QStringLiteral("../app_plugins"))
    };
    pluginSystem->setPluginDirectories(pluginDirs);

    connect(pluginSystem, &PluginManager::pluginDiscovered, this, [](const QString& pluginId) {
        qInfo() << "发现插件:" << pluginId;
    });
    connect(pluginSystem, &PluginManager::pluginLoaded, this, [](const QString& pluginId) {
        qInfo() << "插件已加载:" << pluginId;
    });
    connect(pluginSystem, &PluginManager::pluginStarted, this, [](const QString& pluginId) {
        qInfo() << "插件已启动:" << pluginId;
    });
    connect(pluginSystem, &PluginManager::pluginStarted, this, &QtMusic::mountPluginWidget);
    connect(pluginSystem, &PluginManager::pluginAboutToStop, this, &QtMusic::unmountPluginWidget);
    connect(pluginSystem, &PluginManager::pluginStopped, this, [](const QString& pluginId) {
        qInfo() << "插件已停止:" << pluginId;
    });
    connect(pluginSystem, &PluginManager::pluginStopped, this, &QtMusic::unmountPluginWidget);
    connect(pluginSystem, &PluginManager::pluginAboutToUnload, this, &QtMusic::unmountPluginWidget);
    connect(pluginSystem, &PluginManager::pluginUnloaded, this, [](const QString& pluginId) {
        qInfo() << "插件已卸载:" << pluginId;
    });
    connect(pluginSystem, &PluginManager::pluginUnloaded, this, &QtMusic::unmountPluginWidget);
    connect(pluginSystem, &PluginManager::pluginReloaded, this, [](const QString& pluginId) {
        qInfo() << "插件已热重载:" << pluginId;
    });
    connect(pluginSystem, &PluginManager::pluginDisabled, this, [](const QString& pluginId) {
        qInfo() << "插件已禁用:" << pluginId;
    });
    connect(pluginSystem, &PluginManager::pluginEnabled, this, [](const QString& pluginId) {
        qInfo() << "插件已启用:" << pluginId;
    });
    connect(pluginSystem, &PluginManager::pluginLoadFailed, this, [](const QString& filePath, const QString& errorString) {
        qWarning() << "插件加载失败:" << filePath << errorString;
    });

    if (pluginControlPage)
    {
        pluginControlPage->setPluginManager(pluginSystem);
    }
    pluginSystem->autoLoad();
}

void QtMusic::publishUserSessionChanged()
{
    if (!corePluginAdapter)
    {
        return;
    }

    if (corePluginAdapter->httpClientManager())
    {
        corePluginAdapter->httpClientManager()->setServerUrl(mediaBaseUrl);
        corePluginAdapter->httpClientManager()->setToken(authSession.token());
    }
    if (downloadRuntime)
    {
        downloadRuntime->setMediaBaseUrl(
            QUrl(mediaBaseUrl));
    }

    if (corePluginAdapter->eventManager())
    {
        QVariantMap payload;
        payload.insert(QStringLiteral("loggedIn"), authSession.isLoggedIn());
        payload.insert(QStringLiteral("userId"), authSession.userId());
        payload.insert(QStringLiteral("username"), authSession.currentLoginName());
        corePluginAdapter->eventManager()->publish(PluginEvents::UserSessionChanged, payload);
    }
}

void QtMusic::initUi()
{
    this->setWindowFlag(Qt::FramelessWindowHint);
    setAcceptDrops(true);
    setWindowIcon(QIcon(":/images/tubiao.png"));
    ui->max->setEnabled(true);
    ThemeRuntime::instance().registerWidget(this);


    trayIcon = new QSystemTrayIcon(this);
    trayIcon->setIcon(QIcon(":/images/tubiao.png"));
    trayMenu = new QMenu(this);
    trayMenu->addAction("显示", this, &QWidget::showNormal);
    trayMenu->addAction("退出", this, &QtMusic::onQtMusicQuit);
    trayIcon->setContextMenu(trayMenu);
    trayIcon->show();

    ui->rec->setIconAndText(":/images/rec.png", "推荐", 0);
    ui->radio->setIconAndText(":/images/radio.png", "电台", 1);
    ui->music->setIconAndText(":/images/music.png", "音乐馆", 2);
    ui->like->setIconAndText(":/images/like.png", "我喜欢", 3);
    ui->local->setIconAndText(":/images/local.png", "本地下载", 4);
    ui->recent->setIconAndText(":/images/recent.png", "最近播放", 5);

    const bool networkEnabled = networkFeaturesEnabled();
    ui->rec->setVisible(networkEnabled);
    ui->radio->setVisible(networkEnabled);
    ui->music->setVisible(networkEnabled);
    ui->music->setVisible(false);
    ui->lineEdit->setVisible(networkEnabled);
    pluginWidgetHost = new PluginWidgetHost(ui->stackedWidget, this);
    if (pluginSystem) pluginSystem->setWidgetHost(pluginWidgetHost);
    pluginWidgetHost->registerNavigationTarget(
        PluginNavigationPlacement::MyMusic,
        ui->myMusicPluginHost,
        ui->myMusicPluginLayout);
    pluginWidgetHost->registerNavigationTarget(
        PluginNavigationPlacement::OnlineMusic,
        ui->onlineMusicPluginHost,
        ui->onlineMusicPluginLayout);
    connect(pluginWidgetHost, &PluginWidgetHost::pluginEntryClicked, this, &QtMusic::showPluginWidgetPage);
    connect(pluginWidgetHost, &PluginWidgetHost::currentPluginPageRemoved, this, [this](const QString&) {
        showMainPage();
    });

    initDownloadPage();
    initModulePages();


    ui->stackedWidget->setCurrentIndex(4);
    currentPage = ui->localPage;

    ui->local->showAnimal(true);


    srand(time(NULL));
    ui->recMusicBox->initRecBoxUi(randomPiction(), 1);
    ui->supplyMuscBox->initRecBoxUi(randomPiction(), 2);

    ui->likePage->setCommonPageUI("我喜欢", ":/images/ilikebg.png");
    ui->localPage->setCommonPageUI("本地音乐", ":/images/localbg.png");
    ui->recentPage->setCommonPageUI("最近播放", ":/images/recentbg.png");


    ui->play->setIconStem(QStringLiteral("play_2"));
    ui->playMode->setIconStem(QStringLiteral("shuffle_2"));


    volumeTool = new VolumeTool(this);
}

