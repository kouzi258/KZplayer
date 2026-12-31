#include "onlinemusicplugin.h"

#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include "interface/IMvLibraryService.h"
#include "onlinemusicpage.h"
#include "accountpanel.h"

#include <QIcon>

#include <utility>

namespace {
const QString PluginId = QStringLiteral("qt_music.online_music");
}

OnlineMusicPlugin::OnlineMusicPlugin(QObject* parent) : QObject(parent) {}
OnlineMusicPlugin::~OnlineMusicPlugin() { cleanup(); }
QString OnlineMusicPlugin::name() const { return QStringLiteral("音乐馆"); }
QString OnlineMusicPlugin::version() const { return QStringLiteral("0.4.1"); }
QString OnlineMusicPlugin::description() const
{ return QStringLiteral("浏览已配对服务器的曲库，并使用宿主播放、缓存与下载能力"); }
QString OnlineMusicPlugin::author() const { return QStringLiteral("QtMusic"); }
void OnlineMusicPlugin::setCore(IBasePlugin* core) { m_core = core; }
IBasePlugin* OnlineMusicPlugin::core() const { return m_core; }
QStringList OnlineMusicPlugin::dependencies() const { return {}; }
IBaseEventBus* OnlineMusicPlugin::eventManager() const
{ return m_core ? m_core->eventManager() : nullptr; }
IDatabaseManager* OnlineMusicPlugin::databaseManager() const
{ return m_core ? m_core->databaseManager() : nullptr; }
ILogManager* OnlineMusicPlugin::logManager() const
{ return m_core ? m_core->logManager() : nullptr; }
IHttpClientManager* OnlineMusicPlugin::httpClientManager() const
{ return m_core ? m_core->httpClientManager() : nullptr; }
IConfigManager* OnlineMusicPlugin::configManager() const
{ return m_core ? m_core->configManager() : nullptr; }
IThemeManager* OnlineMusicPlugin::themeManager() const
{ return m_core ? m_core->themeManager() : nullptr; }
IHostMediaActions* OnlineMusicPlugin::hostMediaActions() const
{ return m_core ? m_core->hostMediaActions() : nullptr; }

bool OnlineMusicPlugin::initialize()
{
    if (m_page) return true;
    auto* provider = dynamic_cast<IHostCapabilityProvider*>(m_core);
    QObject* capability = provider
        ? provider->hostCapability(PluginCapabilities::LanLibrary)
        : nullptr;
    m_service = qobject_cast<ILanLibraryService*>(capability);
    m_serviceObject = capability;
    m_accountObject = provider
        ? provider->hostCapability(PluginCapabilities::AccountSession)
        : nullptr;
    m_syncObject = provider
        ? provider->hostCapability(PluginCapabilities::UserDataSync)
        : nullptr;
    m_account = qobject_cast<IAccountSessionService*>(m_accountObject.data());
    m_sync = qobject_cast<IUserDataSyncService*>(m_syncObject.data());
    if (!m_service || !m_account || !m_sync || !hostMediaActions()) return false;

    m_page = new OnlineMusicPage;
    QPointer<QObject> mvObject = provider->hostCapability(PluginCapabilities::MvLibrary);
    if (auto* mvService = qobject_cast<IMvLibraryService*>(mvObject.data())) {
        const auto refreshMv = [this, mvObject] {
            if (!m_page || !mvObject) return;
            QSet<QString> ids;
            if (auto* library = qobject_cast<IMvLibraryService*>(mvObject.data()))
                for (const auto& video : library->videos()) if (!video.preferredUrl().isEmpty()) ids.insert(video.audioAssetId);
            m_page->setMvAssets(ids);
        };
        mvService->observe(m_page, refreshMv); refreshMv();
    }
    connect(m_page, &OnlineMusicPage::mvRequested, this, [this](const QString& assetId) {
        if (m_started && eventManager()) eventManager()->publish(PluginEvents::MvPlaybackRequested, {{"assetId", assetId}});
    });
    m_accountObservationContext = new QObject(this);
    m_accountPanel = new AccountPanel(m_page);
    m_page->setAccountPanel(m_accountPanel);
    if (themeManager()) themeManager()->registerWidget(PluginId, m_page);
    connect(m_page, &OnlineMusicPage::refreshRequested, this, [this]() {
        if (!m_started || !m_serviceObject) return;
        const QString serverId = m_snapshot.activeServerId;
        if (serverId.isEmpty()) m_service->startDiscovery();
        else m_service->synchronize(serverId);
    });
    connect(m_page, &OnlineMusicPage::searchRequested,
            this, [this](const QString& keyword) { applySearch(keyword); });
    connect(m_page, &OnlineMusicPage::playRequested, this,
            [this](const QList<HostMediaTrack>& tracks, int index) {
        if (!m_started) return;
        QString error;
        if (!hostMediaActions()->playQueue(tracks, index, &error)) reportActionError(error);
    });
    connect(m_page, &OnlineMusicPage::downloadRequested, this,
            [this](const HostMediaTrack& track) {
        if (!m_started) return;
        QString error;
        if (!hostMediaActions()->download(track, &error)) reportActionError(error);
    });
    connect(m_page, &OnlineMusicPage::favoriteRequested, this,
            [this](const HostMediaTrack& track, bool liked) {
        if (!m_started || !m_accountObject || !m_syncObject) return;
        QString error;
        if (!hostMediaActions()->setFavoriteProjection(track, liked, &error)) {
            reportActionError(error);
            return;
        }
        m_pendingFavoriteIds.insert(track.mediaId);
        m_optimisticFavorites.insert(track.mediaId, liked);
        QSet<QString> ids;
        for (const LanLibraryTrack& row : m_snapshot.tracks)
            if (row.favorite && row.media.requestContextId == m_snapshot.activeServerId)
                ids.insert(row.media.mediaId);
        for (auto it = m_optimisticFavorites.cbegin();
             it != m_optimisticFavorites.cend(); ++it)
        {
            if (it.value()) ids.insert(it.key());
            else ids.remove(it.key());
        }
        m_page->setFavoriteIds(ids);
        m_page->setPendingFavoriteIds(m_pendingFavoriteIds, false);
        if (m_account->snapshot().state == AccountSessionState::SignedIn)
            m_sync->synchronize();
    });
    connect(m_page, &OnlineMusicPage::addToPlaylistRequested, this,
            [this](const HostMediaTrack& track) {
        if (!m_started || !eventManager()) return;
        eventManager()->publish(PluginEvents::PluginWidgetOpenRequested,
            {{QStringLiteral("capability"), PluginCapabilities::PlaylistManagement}});
        eventManager()->publish(PluginEvents::PlaylistSelectMusic, {
            {QStringLiteral("musicId"), track.mediaId},
            {QStringLiteral("title"), track.title},
            {QStringLiteral("artist"), track.artist},
            {QStringLiteral("album"), track.album},
            {QStringLiteral("url"), track.streamUrl.toString()},
            {QStringLiteral("coverUrl"), track.coverUrl},
            {QStringLiteral("lyricUrl"), track.lyricUrl},
            {QStringLiteral("downloadUrl"), track.downloadUrl.toString()},
            {QStringLiteral("quality"), track.quality}});
    });
    connect(m_page, &OnlineMusicPage::keepFavoriteOnDeviceRequested,
            this, [this](const HostMediaTrack& track) {
        if (!m_started || !m_syncObject) return;
        QString error;
        if (!m_sync->keepFavoriteOnDevice(track.mediaId, &error))
        {
            reportActionError(error);
            return;
        }
        m_pendingFavoriteIds.remove(track.mediaId);
        m_optimisticFavorites.insert(track.mediaId, true);
        m_deviceOnlyFavoriteIds.insert(track.mediaId);
        applySearch(m_page->searchText());
    });
    connect(m_page, &OnlineMusicPage::hideFavoriteOnDeviceRequested,
            this, [this](const HostMediaTrack& track) {
        if (!m_started || !m_syncObject) return;
        QString error;
        if (!m_sync->hideFavoriteOnDevice(track.mediaId, &error))
        {
            reportActionError(error);
            return;
        }
        m_pendingFavoriteIds.remove(track.mediaId);
        m_optimisticFavorites.insert(track.mediaId, false);
        m_deviceOnlyFavoriteIds.remove(track.mediaId);
        applySearch(m_page->searchText());
    });
    connect(m_accountPanel, &AccountPanel::loginRequested,
            this, [this](const QString& serverId, const QString& username,
                         const QString& password, bool remember) {
        if (m_started && m_accountObject) m_account->login(serverId, username, password, remember);
    });
    connect(m_accountPanel, &AccountPanel::logoutRequested,
            this, [this]() { if (m_started && m_accountObject) m_account->logout(); });
    connect(m_accountPanel, &AccountPanel::registrationRequested, this,
            [this](const QString& serverId, const QString& username, const QString& displayName,
                   const QString& password, bool remember) {
        if (m_started && m_accountObject && m_account->canRegister(serverId))
            m_account->registerAccount(serverId, username, displayName, password, remember);
    });
    connect(m_accountPanel, &AccountPanel::retrySyncRequested,
            this, [this]() { if (m_started && m_syncObject) m_sync->synchronize(); });
    connect(m_accountPanel, &AccountPanel::inboxRequested, this, [this]() {
        if (m_started && eventManager()) eventManager()->publish(
            PluginEvents::PluginWidgetOpenRequested,
            {{QStringLiteral("pluginId"), QStringLiteral("qt_music.mailbox")}});
    });
    connect(m_accountPanel, &AccountPanel::connectionSettingsRequested, this, [this]() {
        if (m_started && eventManager()) eventManager()->publish(
            PluginEvents::PluginWidgetOpenRequested,
            {{QStringLiteral("pluginId"), QStringLiteral("qt_music.lan_library")}});
    });
    m_account->observe(m_accountObservationContext, [this]() {
        if (m_started) refreshAccountPresentation();
    });
    m_sync->observe(m_accountObservationContext, [this]() {
        if (!m_started || !m_syncObject) return;
        const UserDataSyncSnapshot state = m_sync->snapshot();
        if (!state.synchronizing && state.pendingCount == 0
            && state.errorMessage.isEmpty())
        {
            m_pendingFavoriteIds.clear();
            m_optimisticFavorites.clear();
        }
        refreshAccountPresentation();
    });
    return true;
}

bool OnlineMusicPlugin::startPlugin()
{
    if (!m_page && !initialize()) return false;
    if (m_started) return true;
    m_started = true;
    if (eventManager()) eventManager()->subscribe(
        PluginEvents::OnlineSearchRequested,
        IBaseEventBus::Subscription(this, SLOT(onSearchRequested(QString,QVariantMap))));
    if (eventManager()) eventManager()->subscribe(
        PluginEvents::AccountRegistrationRequested,
        IBaseEventBus::Subscription(this, SLOT(onAccountRegistrationRequested(QString,QVariantMap))));
    m_observation = m_service->observeLanLibrary(this,
        [this](const LanLibrarySnapshot& snapshot) { refreshFromHost(snapshot); });
    refreshFromHost(m_service->lanLibrarySnapshot());
    refreshAccountPresentation();
    m_service->startDiscovery();
    return true;
}

bool OnlineMusicPlugin::stopPlugin()
{
    if (!m_started) return true;
    m_started = false;
    disconnect(m_observation);
    m_observation = {};
    if (eventManager()) eventManager()->unsubscribeAll(this);
    return true;
}

void OnlineMusicPlugin::cleanup()
{
    stopPlugin();
    delete m_accountObservationContext;
    m_accountObservationContext = nullptr;
    delete m_page;
    m_page = nullptr;
    m_service = nullptr;
    m_account = nullptr;
    m_sync = nullptr;
    m_serviceObject = nullptr;
    m_accountObject = nullptr;
    m_syncObject = nullptr;
    m_snapshot = {};
    m_pendingFavoriteIds.clear();
    m_optimisticFavorites.clear();
    m_deviceOnlyFavoriteIds.clear();
    m_presentedAccountId.clear();
    m_presentedServerId.clear();
}

QWidget* OnlineMusicPlugin::widget() const { return m_page; }
QString OnlineMusicPlugin::widgetTitle() const { return QStringLiteral("音乐馆"); }
QIcon OnlineMusicPlugin::widgetIcon() const
{ return QIcon(QStringLiteral(":/images/music.png")); }
QString OnlineMusicPlugin::widgetIconStem() const { return QStringLiteral("music"); }

void OnlineMusicPlugin::onSearchRequested(const QString&, const QVariantMap& data)
{
    const QString keyword = data.value(QStringLiteral("keyword")).toString().trimmed();
    if (keyword.isEmpty()) return;
    publishSearchAccepted();
    if (m_page) m_page->setSearchText(keyword);
    applySearch(keyword);
}

void OnlineMusicPlugin::refreshFromHost(const LanLibrarySnapshot& snapshot)
{
    if (!m_started || !m_page) return;
    if (m_snapshot.activeServerId != snapshot.activeServerId) {
        m_pendingFavoriteIds.clear();
        m_optimisticFavorites.clear();
        m_deviceOnlyFavoriteIds.clear();
    }
    m_snapshot = snapshot;
    if (m_accountPanel) {
        QString serverName;
        for (const auto& server : snapshot.servers) {
            if (server.serverId == snapshot.activeServerId) {
                serverName = server.displayName;
                break;
            }
        }
        m_accountPanel->setServerId(snapshot.activeServerId, serverName);
    }
    refreshAccountPresentation();
    applySearch(m_page->searchText());
}

void OnlineMusicPlugin::onAccountRegistrationRequested(const QString&, const QVariantMap& data)
{
    if (!m_started || !m_serviceObject || !m_accountObject || !m_accountPanel) return;
    const QString serverId = data.value(QStringLiteral("serverId")).toString().trimmed();
    if (serverId.isEmpty() || !m_account->canRegister(serverId)) return;
    if (m_snapshot.activeServerId != serverId) m_service->setActiveServer(serverId);
    refreshFromHost(m_service->lanLibrarySnapshot());
    if (m_snapshot.activeServerId == serverId) m_accountPanel->openRegistration();
}

void OnlineMusicPlugin::refreshAccountPresentation()
{
    if (!m_accountPanel || !m_accountObject || !m_syncObject) return;
    const AccountSessionSnapshot account = m_account->snapshot();
    m_accountPanel->setRegistrationAvailable(m_account->canRegister(m_snapshot.activeServerId));
    if (m_presentedAccountId != account.userId || m_presentedServerId != account.serverId)
    {
        m_presentedAccountId = account.userId;
        m_presentedServerId = account.serverId;
        m_pendingFavoriteIds.clear();
        m_optimisticFavorites.clear();
        m_deviceOnlyFavoriteIds.clear();
        applySearch(m_page->searchText());
    }
    const UserDataSyncSnapshot sync = m_sync->snapshot();
    m_accountPanel->render(account, sync);
    m_page->setPendingFavoriteIds(
        m_pendingFavoriteIds,
        !sync.errorMessage.isEmpty());
}

void OnlineMusicPlugin::applySearch(const QString& keyword)
{
    if (!m_page) return;
    const QString needle = keyword.trimmed();
    QList<HostMediaTrack> tracks;
    QSet<QString> favorites;
    QSet<QString> localSources;
    QSet<QString> downloads;
    QHash<QString, QString> syncStates;
    for (const LanLibraryTrack& row : m_snapshot.tracks) {
        if (m_snapshot.activeServerId.isEmpty()
            || row.media.requestContextId != m_snapshot.activeServerId) continue;
        if (!needle.isEmpty() && !row.media.title.contains(needle,Qt::CaseInsensitive)
            && !row.media.artist.contains(needle,Qt::CaseInsensitive)
            && !row.media.album.contains(needle,Qt::CaseInsensitive)) continue;
        tracks.append(row.media);
        if (row.favorite) favorites.insert(row.media.mediaId);
        if (row.hasLocalSource) localSources.insert(row.media.mediaId);
        if (row.downloadComplete) downloads.insert(row.media.mediaId);
        if (row.favoriteSyncState == QStringLiteral("synced"))
            syncStates.insert(row.media.mediaId, row.favoriteSyncState);
    }
    for (auto it = m_optimisticFavorites.cbegin();
         it != m_optimisticFavorites.cend(); ++it)
    {
        if (it.value()) favorites.insert(it.key());
        else favorites.remove(it.key());
    }
    for (const QString& mediaId : std::as_const(m_deviceOnlyFavoriteIds))
        syncStates.insert(mediaId, QStringLiteral("local_only"));
    m_page->setPageTitle(needle.isEmpty() ? tr("音乐馆") : tr("搜索：%1").arg(keyword.trimmed()));
    m_page->setTracks(tracks);
    m_page->setFavoriteIds(favorites);
    m_page->setTrackIndicators(localSources, downloads, syncStates);
    if (!m_snapshot.enabled) m_page->setError(tr("局域网服务未启用"));
    else if (m_snapshot.activeServerId.isEmpty()) m_page->setError(tr("请先在局域网音乐中连接服务器"));
    else if (m_snapshot.syncing) m_page->setLoading(tr("正在同步服务器曲库…"));
    else if (needle.isEmpty() && !m_snapshot.statusMessage.isEmpty() && tracks.isEmpty())
        m_page->setError(m_snapshot.statusMessage);
}

void OnlineMusicPlugin::publishSearchAccepted()
{
    if (eventManager()) eventManager()->publish(PluginEvents::OnlineSearchAccepted,
        {{QStringLiteral("pluginId"), PluginId}});
}

void OnlineMusicPlugin::reportActionError(const QString& error)
{
    if (m_page) m_page->setError(error.isEmpty() ? tr("操作失败") : error);
    if (logManager()) logManager()->logWarning(QStringLiteral("OnlineMusic"), error);
}
