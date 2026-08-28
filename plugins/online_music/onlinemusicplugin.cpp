#include "onlinemusicplugin.h"

#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include "onlinefavoritecontroller.h"
#include "onlinemusicpage.h"
#include "onlinemusicrepository.h"

#include <QIcon>

namespace
{
const QString PluginId =
    QStringLiteral("qt_music.online_music");
}

OnlineMusicPlugin::OnlineMusicPlugin(
    QObject* parent)
    : QObject(parent)
    , m_core(nullptr)
{
}

OnlineMusicPlugin::~OnlineMusicPlugin()
{
    cleanup();
}

QString OnlineMusicPlugin::name() const
{
    return QStringLiteral("音乐馆");
}

QString OnlineMusicPlugin::version() const
{
    return QStringLiteral("0.1.0");
}

QString OnlineMusicPlugin::description() const
{
    return QStringLiteral(
        "在线浏览、搜索、播放、下载与收藏同步");
}

QString OnlineMusicPlugin::author() const
{
    return QStringLiteral("QtMusic");
}

void OnlineMusicPlugin::setCore(
    IBasePlugin* core)
{
    m_core = core;
}

IBasePlugin* OnlineMusicPlugin::core() const
{
    return m_core;
}

QStringList OnlineMusicPlugin::dependencies() const
{
    return {};
}

IBaseEventBus*
OnlineMusicPlugin::eventManager() const
{
    return m_core ? m_core->eventManager() : nullptr;
}

IDatabaseManager*
OnlineMusicPlugin::databaseManager() const
{
    return m_core
        ? m_core->databaseManager()
        : nullptr;
}

ILogManager*
OnlineMusicPlugin::logManager() const
{
    return m_core ? m_core->logManager() : nullptr;
}

IHttpClientManager*
OnlineMusicPlugin::httpClientManager() const
{
    return m_core
        ? m_core->httpClientManager()
        : nullptr;
}

IConfigManager*
OnlineMusicPlugin::configManager() const
{
    return m_core
        ? m_core->configManager()
        : nullptr;
}

IThemeManager*
OnlineMusicPlugin::themeManager() const
{
    return m_core
        ? m_core->themeManager()
        : nullptr;
}

IUserSessionService*
OnlineMusicPlugin::userSessionService() const
{
    return m_core
        ? m_core->userSessionService()
        : nullptr;
}

IHostMediaActions*
OnlineMusicPlugin::hostMediaActions() const
{
    return m_core
        ? m_core->hostMediaActions()
        : nullptr;
}

bool OnlineMusicPlugin::initialize()
{
    if (m_page)
    {
        return true;
    }
    if (!httpClientManager()
        || !hostMediaActions())
    {
        return false;
    }

    m_page = new OnlineMusicPage;
    m_repository =
        new OnlineMusicRepository(
            httpClientManager(),
            this);
    m_favorites =
        new OnlineFavoriteController(
            httpClientManager(),
            userSessionService(),
            hostMediaActions(),
            this);

    if (themeManager())
    {
        themeManager()->registerWidget(
            PluginId,
            m_page);
    }

    connect(
        m_page,
        &OnlineMusicPage::refreshRequested,
        this,
        &OnlineMusicPlugin::loadList);
    connect(
        m_page,
        &OnlineMusicPage::searchRequested,
        this,
        &OnlineMusicPlugin::search);
    connect(
        m_page,
        &OnlineMusicPage::playRequested,
        this,
        [this](
            const QList<HostMediaTrack>& tracks,
            int index) {
        QString error;
        if (!hostMediaActions()->playQueue(
                tracks,
                index,
                &error))
        {
            m_page->setError(error);
        }
    });
    connect(
        m_page,
        &OnlineMusicPage::downloadRequested,
        this,
        [this](const HostMediaTrack& track) {
        if (!userSessionService()
            || !userSessionService()->isLoggedIn())
        {
            m_page->setError(
                tr("登录后才能下载在线歌曲"));
            return;
        }
        QString error;
        if (!hostMediaActions()->download(
                track,
                &error))
        {
            m_page->setError(error);
        }
    });
    connect(
        m_page,
        &OnlineMusicPage::favoriteRequested,
        m_favorites,
        &OnlineFavoriteController::setFavorite);
    connect(
        m_page,
        &OnlineMusicPage::addToPlaylistRequested,
        this,
        [this](const HostMediaTrack& track) {
        if (!eventManager())
        {
            return;
        }
        eventManager()->publish(
            PluginEvents::PluginWidgetOpenRequested,
            QVariantMap{
                {QStringLiteral("capability"),
                 PluginCapabilities::PlaylistManagement}});
        eventManager()->publish(
            PluginEvents::PlaylistSelectMusic,
            QVariantMap{
                {QStringLiteral("musicId"), track.mediaId},
                {QStringLiteral("title"), track.title},
                {QStringLiteral("artist"), track.artist},
                {QStringLiteral("album"), track.album},
                {QStringLiteral("url"),
                 track.streamUrl.toString()},
                {QStringLiteral("coverUrl"), track.coverUrl},
                {QStringLiteral("lyricUrl"), track.lyricUrl},
                {QStringLiteral("downloadUrl"),
                 track.downloadUrl.toString()},
                {QStringLiteral("quality"), track.quality}});
    });
    connect(
        m_favorites,
        &OnlineFavoriteController::favoriteIdsChanged,
        m_page,
        &OnlineMusicPage::setFavoriteIds);
    connect(
        m_favorites,
        &OnlineFavoriteController::synchronizationFailed,
        this,
        [this](const QString& message) {
        if (logManager())
        {
            logManager()->logWarning(
                QStringLiteral("OnlineMusic"),
                message);
        }
    });
    connect(
        m_repository,
        &OnlineMusicRepository::tracksReady,
        this,
        [this](
            quint64 generation,
            const QList<HostMediaTrack>& tracks) {
        if (!m_started
            || generation != m_activeGeneration)
        {
            return;
        }
        m_visibleTracks = tracks;
        m_page->setTracks(tracks);
        m_page->setFavoriteIds(
            m_favorites->favoriteIds());
    });
    connect(
        m_repository,
        &OnlineMusicRepository::requestFailed,
        this,
        [this](
            quint64 generation,
            const QString& message) {
        if (m_started
            && generation == m_activeGeneration)
        {
            m_page->setError(message);
        }
    });
    return true;
}

bool OnlineMusicPlugin::startPlugin()
{
    if (!m_page && !initialize())
    {
        return false;
    }
    if (m_started)
    {
        return true;
    }
    m_started = true;

    if (eventManager())
    {
        eventManager()->subscribe(
            PluginEvents::OnlineSearchRequested,
            IBaseEventBus::Subscription(
                this,
                SLOT(onSearchRequested(QString,QVariantMap))));
        eventManager()->subscribe(
            PluginEvents::UserSessionChanged,
            IBaseEventBus::Subscription(
                this,
                SLOT(onSessionChanged(QString,QVariantMap))));
        eventManager()->subscribe(
            PluginEvents::OnlineFavoriteRequested,
            IBaseEventBus::Subscription(
                this,
                SLOT(onFavoriteRequested(QString,QVariantMap))));
    }

    if (!networkEnabled())
    {
        m_page->setError(
            tr("网络功能未启用或服务器地址未配置"));
        return true;
    }
    loadList();
    m_favorites->loadRemote();
    return true;
}

bool OnlineMusicPlugin::stopPlugin()
{
    if (!m_started)
    {
        return true;
    }
    m_started = false;
    if (eventManager())
    {
        eventManager()->unsubscribeAll(this);
    }
    if (m_repository)
    {
        m_repository->invalidate();
    }
    if (m_favorites)
    {
        m_favorites->invalidate();
    }
    return true;
}

void OnlineMusicPlugin::cleanup()
{
    stopPlugin();
    if (m_page)
    {
        delete m_page;
        m_page = nullptr;
    }
    if (m_repository)
    {
        delete m_repository;
        m_repository = nullptr;
    }
    if (m_favorites)
    {
        delete m_favorites;
        m_favorites = nullptr;
    }
    m_visibleTracks.clear();
}

QWidget* OnlineMusicPlugin::widget() const
{
    return m_page;
}

QString OnlineMusicPlugin::widgetTitle() const
{
    return QStringLiteral("音乐馆");
}

QIcon OnlineMusicPlugin::widgetIcon() const
{
    return QIcon(
        QStringLiteral(":/images/music.png"));
}

QString OnlineMusicPlugin::widgetIconStem() const
{
    return QStringLiteral("music");
}

void OnlineMusicPlugin::onSearchRequested(
    const QString& eventType,
    const QVariantMap& data)
{
    Q_UNUSED(eventType);
    const QString keyword =
        data.value(QStringLiteral("keyword"))
            .toString()
            .trimmed();
    if (keyword.isEmpty())
    {
        return;
    }
    publishSearchAccepted();
    search(keyword);
}

void OnlineMusicPlugin::onSessionChanged(
    const QString& eventType,
    const QVariantMap& data)
{
    Q_UNUSED(eventType);
    if (!m_favorites)
    {
        return;
    }
    if (data.value(QStringLiteral("loggedIn"))
            .toBool())
    {
        m_favorites->loadRemote();
    }
}

void OnlineMusicPlugin::onFavoriteRequested(
    const QString& eventType,
    const QVariantMap& data)
{
    Q_UNUSED(eventType);
    if (!m_favorites)
    {
        return;
    }
    HostMediaTrack track;
    track.mediaId =
        data.value(QStringLiteral("mediaId"))
            .toString();
    track.title =
        data.value(QStringLiteral("title"))
            .toString();
    track.artist =
        data.value(QStringLiteral("artist"))
            .toString();
    track.album =
        data.value(QStringLiteral("album"))
            .toString();
    track.streamUrl = QUrl(
        data.value(QStringLiteral("streamUrl"))
            .toString());
    track.downloadUrl = QUrl(
        data.value(QStringLiteral("downloadUrl"))
            .toString());
    track.coverUrl =
        data.value(QStringLiteral("coverUrl"))
            .toString();
    track.lyricUrl =
        data.value(QStringLiteral("lyricUrl"))
            .toString();
    track.quality =
        data.value(QStringLiteral("quality"))
            .toString();
    track.durationMs =
        data.value(QStringLiteral("durationMs"))
            .toLongLong();
    m_favorites->setFavorite(
        track,
        data.value(QStringLiteral("liked"))
            .toBool());
}

bool OnlineMusicPlugin::networkEnabled() const
{
    return configManager()
        && configManager()
               ->get(
                   QStringLiteral(
                       "Features/NetworkEnabled"),
                   false)
               .toBool()
        && httpClientManager()
        && !httpClientManager()
                ->serverUrl()
                .trimmed()
                .isEmpty();
}

void OnlineMusicPlugin::loadList()
{
    if (!m_repository || !networkEnabled())
    {
        return;
    }
    m_page->setPageTitle(
        QStringLiteral("音乐馆"));
    m_page->setLoading(
        tr("正在加载在线音乐…"));
    m_activeGeneration =
        m_repository->loadList();
}

void OnlineMusicPlugin::search(
    const QString& keyword)
{
    if (!m_repository || !networkEnabled())
    {
        return;
    }
    const QString trimmed = keyword.trimmed();
    if (trimmed.isEmpty())
    {
        loadList();
        return;
    }
    m_page->setPageTitle(
        tr("搜索：%1").arg(trimmed));
    m_page->setLoading(
        tr("正在搜索“%1”…").arg(trimmed));
    m_activeGeneration =
        m_repository->search(trimmed);
}

void OnlineMusicPlugin::publishSearchAccepted()
{
    if (!eventManager())
    {
        return;
    }
    eventManager()->publish(
        PluginEvents::OnlineSearchAccepted,
        QVariantMap{
            {QStringLiteral("pluginId"), PluginId}});
}
