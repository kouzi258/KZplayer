#ifndef QTMUSIC_H
#define QTMUSIC_H

#include <QWidget>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include "authsession.h"
#include "volumetool.h"
#include "musiclist.h"
#include "commonpage.h"
#include "lyricstimeline.h"
#include "interface/PlaylistLibraryTypes.h"
#include "playbackcoordinator.h"
#include "playbackhistory.h"
#include "interface/HostMediaTrack.h"
#ifdef HAVE_WEBSOCKETS
#include "wsclient.h"
#endif
#include <QSqlDatabase>
#include <QHash>


class DownloadPage;
class CorePluginAdapter;
class PluginControlPage;
class PluginManager;
class PluginWidgetHost;
class QtMusicShell;
class ImmersivePlaybackPage;
class UserSessionService;
class DownloadRuntime;
class HostMediaActionsAdapter;
class AudioOutputController;
class VlcAudioOutputAdapter;
class PlaybackAudioOutputSessionSwitcher;
class AudioOutputHotplugMonitor;
class LibraryCore;
class LibraryScanController;
class LibraryPlaylistBridge;
class LibraryUserDataCoordinator;
class UserTaskRuntime;
class ILanConnectionService;
class ILanLibraryService;
class AccountSessionRuntime;
class UserDataSyncRuntime;
class ServerAdministrationRuntime;
class MusicUploadRuntime;
namespace AudioAnalysis
{
class AudioAnalysisRuntime;
}


QT_BEGIN_NAMESPACE
class QTabWidget;
class QLineEdit;
class QCheckBox;
class QLabel;
class QPushButton;
class QWidget;
class QDragEnterEvent;
class QDropEvent;
class QEvent;
class QResizeEvent;
QT_END_NAMESPACE

class BtForm;

class QtMusic : public QWidget
{
    Q_OBJECT

public:
    explicit QtMusic(
        LibraryCore* libraryCore = nullptr,
        ILanConnectionService* lanConnectionService = nullptr,
        ILanLibraryService* lanLibraryService = nullptr,
        QWidget* parent = nullptr);
    ~QtMusic();

    void initUi();

    void initSqlite();

    void initMusicList();

    void initPlayer();
    void initWebSocket();

    QJsonArray randomPiction();

    void connectSignalAndSlots();

    void updateBtformAnimal();

    void onQtMusicQuit();

    void initAuthPage();
    void initDownloadPage();
    void initModulePages();
    void setAuthMode(bool enabled);
    void showMainPage();
    void updateAuthStatus(const QString& text, bool isError = false);
    void sendAuthRequest(const QString& type, const QJsonObject& payload);
    bool sendWebSocketRequest(const QString& type, const QJsonObject& payload, QString* requestId = nullptr);
    bool isUserLoggedIn() const;
    QString currentLoginUsername() const;
    PluginManager* pluginManager() const;
    bool loadPluginManually(const QString& filePath, QString* errorString = nullptr);
    bool reloadPluginManually(const QString& pluginId, QString* errorString = nullptr);

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event);
    void dropEvent(QDropEvent* event);
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;


private slots:
    void on_quit_clicked();
    void onBtFormClick(int pageId);
    void updateLikeMusicAndPage(bool isLike, const QString& musicId);

    void on_volume_clicked();

    void on_addLocal_clicked();

    void onLrcWordClicked();

    void onPlayMusic();


    void onPlayUpClicked();


    void onPlayDownClicked();


    void onPlaybackModeClicked();

    void onPlayAll(PageType pageType);
    void playAllMusicOfCommonPage(CommonPage* page, MusicList& sourceList, int index);
    void playMusicByIndex(CommonPage* page, int index);


    void setPlayerMuted(bool isMuted);


    void setPlayerVolume(int volume);



    void onPlaybackSnapshotChanged(const PlaybackSnapshot& snapshot);
    void onPlaybackCurrentItemChanged(const PlaybackQueueItem& item);
    void onMusicSliderChanged(float ration);
    void onPlaybackMetadataAvailableChanged(bool available);
    void on_skin_clicked();
    void onAuthLoginClicked();
    void onAuthRegisterClicked();
    void onAuthSkipClicked();
    void onWebSocketMessageReceived(const QJsonObject& message);

    void on_min_clicked();
    void on_max_clicked();

    void onAddToPlaylistRequested(const QString& musicId);
    void onPlaylistPlayRequested(const QList<PlaylistSong>& songs, int index);
    void onPlaylistPluginImportRequested(const QString& eventType, const QVariantMap& data);
    void onPlaylistPluginPlayRequested(const QString& eventType, const QVariantMap& data);
    void onPluginWidgetCloseRequested(const QString& eventType, const QVariantMap& data);
    void onPluginWidgetOpenRequested(const QString& eventType, const QVariantMap& data);
    void onOnlineSearchAccepted(const QString& eventType, const QVariantMap& data);
    void onHostFavoriteProjectionChanged(const HostMediaTrack& track, bool liked);

private:
    void showDownloadPage();
    void returnFromDownloadPage();
    void showModulePage(QWidget* page);
    void returnFromModulePage();
    void showLoginPage();
    void refreshLikePage();
    bool promptLoginRequired(const QString& actionText);
    void importLocalMusicPaths(const QStringList& paths, int targetPlaylistId = -1);
    void reloadLocalMusicLibrary(bool switchToLocalPage);
    void appendImportedLocalMusic(const QStringList& importedPaths, bool switchToLocalPage = true);
    void reloadLibraryProjections();
    void requestLibraryScan(bool switchToLocalPage);
    void refreshUnreadInboxIndicator();
    void initPluginSystem();
    void publishUserSessionChanged();
    void initImmersivePlaybackPage();
    void showImmersivePlaybackPage();
    void hideImmersivePlaybackPage();
    void updateImmersiveLyrics(qint64 positionMs);
    void mountPluginWidget(const QString& pluginId);
    void unmountPluginWidget(const QString& pluginId);
    void showPluginWidgetPage(const QString& pluginId);
    QVector<PlaybackQueueItem> buildPlaybackQueueItems(CommonPage* page, MusicList& sourceList) const;

private:
    LibraryCore* libraryCore;
    LibraryUserDataCoordinator* libraryUserDataCoordinator;
    AccountSessionRuntime* accountSessionRuntime;
    UserDataSyncRuntime* userDataSyncRuntime;
    ServerAdministrationRuntime* serverAdministrationRuntime;
    MusicUploadRuntime* musicUploadRuntime;
    UserTaskRuntime* userTaskRuntime;
    ILanConnectionService* lanConnectionService;
    ILanLibraryService* lanLibraryService;
    LibraryPlaylistBridge* playlistLibraryBridge;
    LibraryScanController* libraryScanController;
    bool switchToLocalAfterScan;
    QtMusicShell* ui;
    PlaybackCoordinator* playbackCoordinator;
    ImmersivePlaybackPage* immersivePlaybackPage;
    AudioAnalysis::AudioAnalysisRuntime* audioAnalysisRuntime;
    DownloadRuntime* downloadRuntime;
    HostMediaActionsAdapter* hostMediaActions;
    AudioOutputController* audioOutputController;
    VlcAudioOutputAdapter* audioOutputBackend;
    PlaybackAudioOutputSessionSwitcher* audioOutputSessionSwitcher;
    AudioOutputHotplugMonitor* audioOutputHotplugMonitor;

    QSystemTrayIcon* trayIcon;
    QMenu* trayMenu;

    QSqlDatabase sqlite;
    MusicList musicList;

    VolumeTool* volumeTool;

    LyricsTimeline lyricsTimeline;

#ifdef HAVE_WEBSOCKETS
    WebSocketClient* wsClient;
#endif

    QWidget* authPage;
    QTabWidget* authTabs;
    QLineEdit* loginUsernameEdit;
    QLineEdit* loginPasswordEdit;
    QCheckBox* loginRememberCheck;
    QLineEdit* registerUsernameEdit;
    QLineEdit* registerPasswordEdit;
    QLineEdit* registerConfirmPasswordEdit;
    QLineEdit* registerNicknameEdit;
    QLineEdit* registerEmailEdit;
    QLineEdit* registerPhoneEdit;
    QLabel* authStatusLabel;

    QString pendingAuthRequestId;
    QString pendingAuthType;
    AuthSession authSession;
    UserSessionService* userSessionService;
    bool authMode;

    QString mediaBaseUrl;
    QString wsUrlText;

    CommonPage* currentPage;
    PlaybackHistory playbackHistory;
    MusicList externalFavoriteMusicList;
    MusicList recentMusicList;     // 最近播放列表
    DownloadPage* downloadPage;
    CommonPage* pageBeforeDownload;
    QPushButton* downloadEntryButton;

    PluginControlPage* pluginControlPage;
    QWidget* pageBeforeModule;

    CorePluginAdapter* corePluginAdapter;
    PluginManager* pluginSystem;
    PluginWidgetHost* pluginWidgetHost;
};
#endif // QTMUSIC_H
