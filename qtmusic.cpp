#include "qtmusic.h"
#include "phoneplaybackbridge.h"
#include "qtmusicshell.h"
#include "music_commands/musiccommandruntime.h"
#include "music_commands/musiccommandcatalog.h"
#include "interface/IPluginMusicTools.h"
#include "music_commands/musictoolservice.h"
#include "music_commands/videocommandexecutor.h"
#include "music_assistant/assistantchatruntime.h"
#ifdef QTMUSIC_HAS_ASSISTANT_VOICE
#include "assistant_voice/assistantvoiceruntime.h"
#endif
#include <QJsonDocument>
#include "qtmusic_helpers.h"
#include "btform.h"
#include "interface/IPluginWidget.h"
#include "interface/IMvPlayerService.h"
#include "playbackbackend.h"
#include "interface/PluginEvents.h"
#include "plugincore.h"
#include "plugincontrolpage.h"
#include "pluginmanager.h"
#include "playlistpluginmessages.h"
#include "pluginwidgethost.h"
#include "immersiveplaybackpage.h"
#include "downloadruntime.h"
#include "hostmediaactionsadapter.h"
#include "audio_analysis/audioanalysisruntime.h"
#include "audio_analysis/musicvisualizationbridge.h"
#include "audio_output/audiooutputcontroller.h"
#include "interface/PluginCapabilities.h"
#include "interface/ILanConnectionService.h"
#include "interface/ILanLibraryService.h"
#include "library_core/librarycore.h"
#include "library_core/mvlibrarybridge.h"
#include "library_core/libraryscancontroller.h"
#include "library_core/libraryplaylistbridge.h"
#include "library_core/libraryuserdatacoordinator.h"
#include "account_sync/accountcredentialstore.h"
#include "account_sync/accountsessionruntime.h"
#include "account_sync/userdatasyncruntime.h"
#include "account_sync/serveradministrationruntime.h"
#include "account_sync/musicuploadruntime.h"
#include "account_sync/musictagruntime.h"
#include "task_core/usertaskruntime.h"
#include "user_data/userdataruntimecontext.h"
#include "user_data/applicationpaths.h"
#include "playback_state/playbacksessionruntime.h"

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
    QWidget* parent,
    std::function<void(int, const QString&)> startupProgress)
    : QWidget(parent)
    , libraryCore(libraryCore)
    , libraryUserDataCoordinator(nullptr)
    , accountSessionRuntime(nullptr)
    , userDataSyncRuntime(nullptr)
    , serverAdministrationRuntime(nullptr)
    , musicUploadRuntime(nullptr)
    , musicTagRuntime(nullptr)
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
    , mediaBaseUrl(buildMediaBaseUrl().toString())
    , trayIcon(nullptr)
    , trayMenu(nullptr)
    , downloadPage(nullptr)
    , downloadEntryButton(nullptr)
    , pluginControlPage(nullptr)
    , corePluginAdapter(nullptr)
    , pluginSystem(nullptr)
    , pluginWidgetHost(nullptr)
{
    const auto reportStartup = [&startupProgress](int progress, const QString& status) {
        if (startupProgress) startupProgress(progress, status);
    };
    reportStartup(74, tr("正在构建音乐界面"));
    writeStartupTrace("QtMusic ctor start");
    ui->setupUi(this);
    writeStartupTrace("after setupUi");
    qDebug() << "媒体服务 base URL:" << mediaBaseUrl;
    writeStartupTrace("after qDebug mediaBaseUrl");

    initUi();
    writeStartupTrace("after initUi");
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
                if (mvLibrary) mvLibrary->requestScan();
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

    reportStartup(80, tr("正在连接音频设备"));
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
        accountSessionRuntime->observe(this, [this]() {
            if (ui) ui->setAccountSnapshot(accountSessionRuntime->snapshot());
        });
        ui->setAccountSnapshot(accountSessionRuntime->snapshot());
        userDataSyncRuntime->observe(this, [this]() {
            refreshUnreadInboxIndicator();
        });
        refreshUnreadInboxIndicator();
        serverAdministrationRuntime = new ServerAdministrationRuntime(
            lanConnectionService,
            accountSessionRuntime,
            this);
        serverAdministrationRuntime->observe(this, [this]() {
            refreshAdministratorAccess();
        });
        refreshAdministratorAccess();
        musicUploadRuntime = new MusicUploadRuntime(
            accountSessionRuntime,
            this);
        if (UserDataRuntimeContext::canWrite())
            musicUploadRuntime->setStorageDirectory(UserDataRuntimeContext::paths().databaseDirectory);
        musicTagRuntime = new MusicTagRuntime(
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

    reportStartup(88, tr("正在加载功能插件"));
    initPluginSystem(startupProgress);
    writeStartupTrace("after initPluginSystem");
    if (qApp)
    {
        QtMusicTheme::applyTheme(*qApp, QtMusicTheme::loadTheme());
        writeStartupTrace("after host theme refresh");
    }

    reportStartup(96, tr("正在整理曲库视图"));
    initMusicList();
    writeStartupTrace("after initMusicList");
    if (libraryScanController)
    {
        libraryScanController->requestFullScan();
    }

    connectSignalAndSlots();
    writeStartupTrace("after connectSignalAndSlots");

    showMainPage();
    playbackSessionRuntime = new PlaybackSessionRuntime(playbackCoordinator, this);
    QString playbackStateError;
    m_restoringPlayback = true;
    const QString playbackDatabaseDirectory = UserDataRuntimeContext::paths().databaseDirectory;
    if (!playbackSessionRuntime->start(playbackDatabaseDirectory.isEmpty() ? QString()
            : QDir(playbackDatabaseDirectory).filePath(QStringLiteral("playback.db")),
            !UserDataRuntimeContext::canWrite(), &playbackStateError))
        qWarning() << "Unable to restore playback preferences:" << playbackStateError;
    m_restoringPlayback = false;
    reportStartup(99, tr("即将进入 QtMusic"));
}

QtMusic::~QtMusic()
{
    if (playbackSessionRuntime) playbackSessionRuntime->shutdown();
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
        corePluginAdapter->unregisterHostCapability(PluginCapabilities::AssistantChat);
        corePluginAdapter->unregisterHostCapability(PluginCapabilities::AssistantVoice);
        corePluginAdapter->unregisterHostCapability(PluginCapabilities::MusicCommands);
        corePluginAdapter->unregisterHostCapability(PluginCapabilities::PlaybackRate);
        corePluginAdapter->unregisterHostCapability(PluginCapabilities::PlaybackBoundary);
        corePluginAdapter->unregisterHostCapability(PluginCapabilities::PhonePlayback);
        corePluginAdapter->unregisterHostCapability(PluginCapabilities::MvLibrary);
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
        corePluginAdapter->unregisterHostCapability(
            PluginCapabilities::MusicTags);
    }
    if (audioOutputController)
    {
        audioOutputController->shutdown();
    }
#ifdef QTMUSIC_HAS_ASSISTANT_VOICE
    delete assistantVoiceRuntime;
    assistantVoiceRuntime = nullptr;
#endif
    delete assistantChatRuntime;
    assistantChatRuntime = nullptr;
    delete musicCommandRuntime;
    musicCommandRuntime = nullptr;
    delete userDataSyncRuntime;
    userDataSyncRuntime = nullptr;
    delete serverAdministrationRuntime;
    serverAdministrationRuntime = nullptr;
    delete musicUploadRuntime;
    musicUploadRuntime = nullptr;
    delete musicTagRuntime;
    musicTagRuntime = nullptr;
    delete accountSessionRuntime;
    accountSessionRuntime = nullptr;
    delete libraryUserDataCoordinator;
    libraryUserDataCoordinator = nullptr;
}

void QtMusic::refreshAdministratorAccess()
{
    const bool administrator = serverAdministrationRuntime
        && serverAdministrationRuntime->snapshot().authorized;
    if (pluginWidgetHost)
        pluginWidgetHost->setAccessAllowed(QStringLiteral("qt_music.admin"), administrator);
    if (pluginControlPage) pluginControlPage->setAdministrator(administrator);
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

bool QtMusic::showPluginWidgetPage(const QString& pluginId)
{
    if (!pluginWidgetHost || !pluginWidgetHost->isAccessAllowed(pluginId))
    {
        return false;
    }

    if (!pluginWidgetHost->contains(pluginId))
    {
        mountPluginWidget(pluginId);
    }
    if (!pluginWidgetHost->contains(pluginId))
    {
        return false;
    }

    if (pluginId == QStringLiteral("qt_music.visualizer"))
    {
        showImmersivePlaybackPage();
        immersivePlaybackPage->showVisualization();
        return true;
    }

    const QList<BtForm*> btForms = findChildren<BtForm*>();
    for (BtForm* btForm : btForms)
    {
        btForm->clearBackground();
    }

    auto* before = ui->stackedWidget->currentWidget();
    currentPage = nullptr;
    updateBtformAnimal();
    auto* opened = pluginWidgetHost->show(pluginId);
    moduleHistory.record(before, ui->stackedWidget->currentWidget());
    return opened && ui->stackedWidget->currentWidget() == opened;
}

void QtMusic::initPluginSystem(const std::function<void(int, const QString&)>& progress)
{
    const QString visualizerId = QStringLiteral("qt_music.visualizer");
    pluginWidgetHost->registerPageTarget(visualizerId, immersivePlaybackPage->visualizationStack());
    connect(pluginWidgetHost, &PluginWidgetHost::pluginPageAvailabilityChanged,
            immersivePlaybackPage, [this, visualizerId](const QString& id, bool available) {
        if (id == visualizerId) immersivePlaybackPage->setVisualizerAvailable(available);
    });
    connect(immersivePlaybackPage, &ImmersivePlaybackPage::visualizationRequested,
            pluginWidgetHost, [this, visualizerId] { pluginWidgetHost->show(visualizerId); });
    corePluginAdapter = new CorePluginAdapter(this);
    mvLibrary = new MvLibraryBridge(libraryCore, QCoreApplication::applicationDirPath(), corePluginAdapter);
    mvLibrary->setLanConnectionService(lanConnectionService);
    if (lanLibraryService) lanLibraryService->observeLanLibrary(mvLibrary,
        [this](const LanLibrarySnapshot&) { mvLibrary->refreshRemoteBindings(); });
    corePluginAdapter->registerHostCapability(PluginCapabilities::MvLibrary, mvLibrary);
    connect(mvLibrary, &MvLibraryBridge::changed, this, &QtMusic::reloadLibraryProjections);
    if (userTaskRuntime) connect(userTaskRuntime, &UserTaskRuntime::importFinished, mvLibrary,
        [this](const QString&, const QStringList&, int, const QString&) { mvLibrary->requestScan(); });
    for (auto* page : {ui->localPage, ui->likePage, ui->recentPage})
        connect(page, &CommonPage::mvRequested, this, &QtMusic::playBoundMv);
    corePluginAdapter->setHostMediaActions(hostMediaActions);
    musicCommandRuntime = new MusicCommandRuntime([this] {
        if (!playbackCoordinator) return QJsonObject{{"state", "unavailable"}};
        const PlaybackSnapshot snapshot = playbackCoordinator->snapshot();
        QString state;
        switch (snapshot.status) {
        case PlaybackStatus::Empty: state = QStringLiteral("empty"); break;
        case PlaybackStatus::Resolving: state = QStringLiteral("resolving"); break;
        case PlaybackStatus::Recovering: state = QStringLiteral("recovering"); break;
        case PlaybackStatus::Opening: state = QStringLiteral("opening"); break;
        case PlaybackStatus::Buffering: state = QStringLiteral("buffering"); break;
        case PlaybackStatus::Playing: state = QStringLiteral("playing"); break;
        case PlaybackStatus::Paused: state = QStringLiteral("paused"); break;
        case PlaybackStatus::Stopped: state = QStringLiteral("stopped"); break;
        case PlaybackStatus::Ended: state = QStringLiteral("ended"); break;
        case PlaybackStatus::Failed: state = QStringLiteral("failed"); break;
        }
        return QJsonObject{{"state", state}, {"title", snapshot.currentItem.title},
            {"artist", snapshot.currentItem.artist}, {"positionMs", snapshot.positionMs},
            {"durationMs", snapshot.durationMs}};
    }, corePluginAdapter);
    MusicToolContext commandContext;
    musicCommandRuntime->requirePluginBindings();
    commandContext.library = libraryCore;
    commandContext.playback = [this] { return playbackCoordinator->snapshot(); };
    commandContext.queue = [this] { return playbackCoordinator->queueSnapshot(); };
    commandContext.playIndex = [this](int index) { playbackCoordinator->playIndex(index); };
    commandContext.favorite = [this](const PlaybackQueueItem& item, bool liked) {
        if (!UserDataRuntimeContext::canWrite() || !libraryUserDataCoordinator
            || favoriteRetries.contains(item.musicId)) return false;
        HostMediaTrack track;
        track.mediaId = item.musicId;
        track.title = item.title;
        track.artist = item.artist;
        track.album = item.album;
        track.durationMs = item.durationMs;
        track.streamUrl = item.url;
        track.downloadUrl = QUrl(item.downloadUrl);
        track.coverUrl = item.coverUrl;
        track.lyricUrl = item.lyricUrl;
        track.quality = item.quality;
        QString error;
        if (libraryUserDataCoordinator->trySetFavorite(track, liked, &error) != FavoriteWriteResult::Saved)
            return false;
        onHostFavoriteProjectionChanged(track, liked);
        if (userDataSyncRuntime) userDataSyncRuntime->synchronize();
        return true;
    };
    commandContext.identity = [this] {
        MusicToolIdentity identity;
        if (accountSessionRuntime) {
            const auto account = accountSessionRuntime->snapshot();
            if (account.state == AccountSessionState::SignedIn || account.state == AccountSessionState::Refreshing) {
                identity.accountId = account.userId;
                identity.scope = QString::fromUtf8(QJsonDocument(QJsonArray{account.serverId,account.userId}).toJson(QJsonDocument::Compact));
                identity.baseUrl = accountSessionRuntime->serverBaseUrl();
                identity.request = accountSessionRuntime->accountRequestContext();
                return identity;
            }
        }
        // Anonymous library reads use the single paired server; never guess
        // which server the user meant when several are available.
        if (lanConnectionService) {
            int usable=0;
            for (const auto& candidate : lanConnectionService->candidates()) {
                const auto request=lanConnectionService->requestContext(candidate.serverId);
                if (!request.isValid() || candidate.addresses.isEmpty()) continue;
                ++usable; identity.request=request; identity.baseUrl=candidate.addresses.first();
            }
            if (usable != 1) { identity.request={}; identity.baseUrl={}; }
        }
        return identity;
    };
    commandContext.control = [this](const QString& command,const QVector<PlaybackQueueItem>& queue) {
        if (command=="play") playbackCoordinator->replaceQueue(queue,0);
        else if (command=="pause") playbackCoordinator->pause();
        else if (command=="resume") playbackCoordinator->play();
        else if (command=="stop") playbackCoordinator->stop();
        else if (command=="next") playbackCoordinator->next();
        else if (command=="previous") playbackCoordinator->previous();
    };
    commandContext.observePlayback = [this](QObject* context,std::function<void()> callback) {
        connect(playbackCoordinator,&PlaybackCoordinator::snapshotChanged,context,
            [callback](const PlaybackSnapshot&) { callback(); },Qt::QueuedConnection);
        connect(playbackCoordinator,&PlaybackCoordinator::controlIntentChanged,context,
            [callback](quint64) { callback(); },Qt::QueuedConnection);
    };
    commandContext.playlistsChanged = [this] {
        QMetaObject::invokeMethod(this,[this] {
            reloadLibraryProjections();
            if (userDataSyncRuntime) userDataSyncRuntime->synchronize();
        },Qt::QueuedConnection);
    };
    configureApplicationCommands(commandContext);
    auto* musicTools = new MusicToolService(std::move(commandContext),musicCommandRuntime);
    musicCommandRuntime->setExecutor(musicTools);
    auto* videoTools = new VideoCommandExecutor([this]() -> QObject* {
        return pluginSystem ? pluginSystem->pluginCapability(
            PluginCapabilities::MvPlayer, QStringLiteral(">=1.0.0 <2.0.0")) : nullptr;
    }, [this] {
        if (!pluginSystem) return;
        showPluginWidgetPage(pluginSystem->pluginIdForCapability(PluginCapabilities::MvPlayer));
        if (isMinimized()) showNormal();
        else show();
        raise();
        activateWindow();
    }, 15000, musicCommandRuntime);
    configureBoundVideoCommands(videoTools);
    corePluginAdapter->registerHostCapability(PluginCapabilities::PlaybackRate, playbackCoordinator->playbackBackend());
    corePluginAdapter->registerHostCapability(PluginCapabilities::PlaybackBoundary, playbackCoordinator);
    auto* phone = new PhonePlaybackBridge(musicList, playbackCoordinator, corePluginAdapter);
    if (UserDataRuntimeContext::canWrite()) phone->setInboxDirectory(localMusicImportDir());
    connect(phone,&PhonePlaybackBridge::audioArrived,this,[this](const QString& file) {
        appendImportedLocalMusic({file},false);
    },Qt::QueuedConnection);
    corePluginAdapter->registerHostCapability(PluginCapabilities::PhonePlayback,phone);
    if (accountSessionRuntime) accountSessionRuntime->observe(musicTools,[musicTools] { musicTools->refreshIdentity(); });
    if (lanConnectionService) lanConnectionService->observe(musicTools,[musicTools] { musicTools->refreshIdentity(); });
    corePluginAdapter->registerHostCapability(PluginCapabilities::MusicCommands, musicCommandRuntime);
    const auto chatDirectory = UserDataRuntimeContext::paths().databaseDirectory;
    assistantChatRuntime = new AssistantChatRuntime(musicCommandRuntime,
        chatDirectory.isEmpty() ? QString() : QDir(chatDirectory).filePath("assistant_chat.sqlite"),
        UserDataRuntimeContext::canWrite(),
        [this] { return qint64(playbackCoordinator->snapshot().controlRevision); }, corePluginAdapter);
    connect(musicTools, &MusicCommandExecutor::contextInvalidated,
            assistantChatRuntime, &AssistantChatRuntime::invalidateContext);
    corePluginAdapter->registerHostCapability(PluginCapabilities::AssistantChat, assistantChatRuntime);
#ifdef QTMUSIC_HAS_ASSISTANT_VOICE
    assistantVoiceRuntime = new AssistantVoiceRuntime(corePluginAdapter->eventManager(), VoiceMcpConfig::local(), corePluginAdapter);
    corePluginAdapter->registerHostCapability(PluginCapabilities::AssistantVoice, assistantVoiceRuntime);
#endif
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
    if (musicTagRuntime)
    {
        corePluginAdapter->registerHostCapability(
            PluginCapabilities::MusicTags,
            musicTagRuntime);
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
    }
    corePluginAdapter->initialize();
    corePluginAdapter->startPlugin();

    if (corePluginAdapter->eventManager() && audioAnalysisRuntime && playbackCoordinator)
    {
        auto* bridge = new AudioAnalysis::MusicVisualizationBridge(
            corePluginAdapter->eventManager(), audioAnalysisRuntime->bus(), corePluginAdapter);
        connect(playbackCoordinator,
                &PlaybackCoordinator::snapshotChanged,
                bridge,
                &AudioAnalysis::MusicVisualizationBridge::updatePlayback);
        connect(bridge, &AudioAnalysis::MusicVisualizationBridge::commandRequested,
                playbackCoordinator, [this](const QString& command) {
            if (command == QStringLiteral("toggle")) playbackCoordinator->togglePlayback();
            else if (command == QStringLiteral("previous")) playbackCoordinator->previous();
            else if (command == QStringLiteral("next")) playbackCoordinator->next();
        });
        bridge->updatePlayback(playbackCoordinator->snapshot());
    }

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
        corePluginAdapter->eventManager()->subscribe(PluginEvents::MvPlaybackRequested,
            IBaseEventBus::Subscription(this, SLOT(onMvPlaybackRequested(QString,QVariantMap))));
        corePluginAdapter->eventManager()->subscribe(PluginEvents::MvPlaybackActivated,
            IBaseEventBus::Subscription(this, SLOT(onMvPlaybackActivated(QString,QVariantMap))));
        corePluginAdapter->eventManager()->subscribe(PluginEvents::MvAudioRequested,
            IBaseEventBus::Subscription(this, SLOT(onMvAudioRequested(QString,QVariantMap))));
    }

    pluginSystem = new PluginManager(this);
    connect(pluginSystem, &PluginManager::activeToolProviderChanged, musicCommandRuntime,
        [this, videoTools](const QString& id, QObject* provider) {
            musicCommandRuntime->setPluginTools(id, provider);
            if (id == QStringLiteral("qt_music.mv_player")) {
                auto* executor = qobject_cast<IMvPlayerService*>(provider) ? videoTools : nullptr;
                if (auto* manifest = qobject_cast<IPluginToolReadme*>(provider))
                    musicCommandRuntime->setVideoExecutor(executor, readToolDefinitions(manifest->toolReadme()));
                else
                    musicCommandRuntime->setVideoExecutor(executor); // Older MV plugins use the original interface.
            }
        });
    qInfo() << "AI tool README:" << musicCommandRuntime->catalogReadmePath();
    connect(playbackCoordinator, &PlaybackCoordinator::snapshotChanged, this, [this](const PlaybackSnapshot& snapshot) {
        if (!pluginSystem || snapshot.status != PlaybackStatus::Playing || !playbackCoordinator->isPlaybackRequested()) return;
        auto* object = pluginSystem->pluginCapability(PluginCapabilities::MvPlayer, QStringLiteral(">=1.0.0 <2.0.0"));
        auto* player = object ? qobject_cast<IMvPlayerService*>(object) : nullptr;
        if (!player) return;
        const auto state = player->videoState().value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("playing") || state == QStringLiteral("opening") || state == QStringLiteral("buffering"))
            player->executeVideoCommand(QStringLiteral("video.pause"), {}, nullptr);
    });
    pluginSystem->setWidgetHost(pluginWidgetHost);
    pluginSystem->setCorePlugin(corePluginAdapter);
    pluginSystem->setAutoLoadEnabled(true);
    pluginSystem->setHotReloadEnabled(true);

    pluginSystem->setPluginDirectories(
        QtMusicPaths::packageCandidates(QStringLiteral("app_plugins")));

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

    if (progress) {
        pluginSystem->autoLoad([&](int index, int total) {
            if (total == 0) {
                progress(88, tr("正在读取插件信息"));
                return;
            }
            progress(88 + 8 * (index - 1) / total, tr("正在准备功能插件   %1 / %2").arg(index).arg(total));
        });
    } else {
        pluginSystem->autoLoad();
    }
    // Fill the hidden management table once, then subscribe to future changes.
    if (pluginControlPage)
        pluginControlPage->setPluginManager(pluginSystem);
}

void QtMusic::initUi()
{
    this->setWindowFlag(Qt::FramelessWindowHint);
    setAcceptDrops(true);
    setWindowIcon(QApplication::windowIcon());
    ui->max->setEnabled(true);
    ThemeRuntime::instance().registerWidget(this);


    trayIcon = new QSystemTrayIcon(this);
    trayIcon->setIcon(windowIcon());
    trayIcon->setToolTip(QStringLiteral("QtMusic"));
    trayMenu = new QMenu(this);
    trayMenu->addAction("显示", this, &QWidget::showNormal);
    trayMenu->addAction("退出", this, &QtMusic::onQtMusicQuit);
    trayIcon->setContextMenu(trayMenu);
    trayIcon->show();

    ui->rec->setIconAndText(":/images/rec.png", "推荐", 0);
    ui->radio->setIconAndText(":/images/radio.png", "电台", 1);
    ui->music->setIconAndText(":/images/music.png", "音乐馆", 2);
    ui->like->setIconAndText(":/images/like.png", "我喜欢", 3);
    ui->local->setIconAndText(":/images/local.png", "本地音乐", 4);
    ui->recent->setIconAndText(":/images/recent.png", "最近播放", 5);

    const bool networkEnabled = networkFeaturesEnabled();
    ui->rec->setVisible(networkEnabled);
    ui->radio->setVisible(networkEnabled);
    ui->music->setVisible(networkEnabled);
    ui->music->setVisible(false);
    ui->lineEdit->setVisible(networkEnabled);
    pluginWidgetHost = new PluginWidgetHost(ui->stackedWidget, this);
    pluginWidgetHost->setAccessAllowed(QStringLiteral("qt_music.admin"), false);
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
    connect(pluginWidgetHost, &PluginWidgetHost::currentPluginPageRemoved, this, [this](const QString& id) {
        if (id != QStringLiteral("qt_music.visualizer")) returnFromModulePage();
    });

    initDownloadPage();
    initModulePages();


    ui->stackedWidget->setCurrentWidget(ui->localPage);
    currentPage = ui->localPage;

    updateBtformAnimal();


    srand(time(NULL));
    ui->recMusicBox->initRecBoxUi(randomPiction(), 1);
    ui->supplyMuscBox->initRecBoxUi(randomPiction(), 2);

    ui->likePage->setCommonPageUI("我喜欢");
    ui->localPage->setCommonPageUI("本地音乐");
    ui->recentPage->setCommonPageUI("最近播放");


    ui->play->setIconStem(QStringLiteral("play_2"));
    ui->playMode->setIconStem(QStringLiteral("shuffle_2"));


    volumeTool = new VolumeTool(this);
}

