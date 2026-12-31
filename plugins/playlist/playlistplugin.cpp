#include "playlistplugin.h"

#include "interface/PluginEvents.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/IPlaylistLibrary.h"
#include "interface/PluginCapabilities.h"
#include "music.h"
#include "playlistmodulepage.h"
#include "playlistpluginmessages.h"

#include <QIcon>

PlaylistPlugin::PlaylistPlugin(QObject* parent)
    : QObject(parent)
    , m_core(nullptr)
    , m_page(nullptr)
{
}

PlaylistPlugin::~PlaylistPlugin()
{
    cleanup();
}

QString PlaylistPlugin::name() const
{
    return QStringLiteral("歌单");
}

QString PlaylistPlugin::version() const
{
    return QStringLiteral("0.1.0");
}

QString PlaylistPlugin::description() const
{
    return QStringLiteral("QtMusic 歌单功能插件");
}

QString PlaylistPlugin::author() const
{
    return QStringLiteral("QtMusic");
}

void PlaylistPlugin::setCore(IBasePlugin* core)
{
    m_core = core;
}

IBasePlugin* PlaylistPlugin::core() const
{
    return m_core;
}

QStringList PlaylistPlugin::dependencies() const
{
    return {};
}

IBaseEventBus* PlaylistPlugin::eventManager() const
{
    return m_core ? m_core->eventManager() : nullptr;
}

IDatabaseManager* PlaylistPlugin::databaseManager() const
{
    return m_core ? m_core->databaseManager() : nullptr;
}

ILogManager* PlaylistPlugin::logManager() const
{
    return m_core ? m_core->logManager() : nullptr;
}

IHttpClientManager* PlaylistPlugin::httpClientManager() const
{
    return m_core ? m_core->httpClientManager() : nullptr;
}

IConfigManager* PlaylistPlugin::configManager() const
{
    return m_core ? m_core->configManager() : nullptr;
}

IThemeManager* PlaylistPlugin::themeManager() const
{
    return m_core ? m_core->themeManager() : nullptr;
}

bool PlaylistPlugin::initialize()
{
    if (!m_page)
    {
        auto* provider = dynamic_cast<IHostCapabilityProvider*>(m_core);
        QObject* capabilityObject = provider
            ? provider->hostCapability(PluginCapabilities::PlaylistLibrary)
            : nullptr;
        auto* playlistLibrary = qobject_cast<IPlaylistLibrary*>(capabilityObject);
        if (!playlistLibrary)
        {
            return false;
        }
        m_page = new PlaylistModulePage(playlistLibrary);
        connect(m_page, &PlaylistModulePage::importFilesToPlaylist, this, [this](const QStringList& paths, int playlistId) {
            if (!eventManager())
            {
                return;
            }
            eventManager()->publish(PluginEvents::PlaylistImportFilesRequested,
                                     PlaylistPluginMessages::importFilesRequestedPayload(paths, playlistId));
        });
        connect(m_page, &PlaylistModulePage::playPlaylistRequested, this, [this](const QList<PlaylistSong>& songs, int index) {
            if (!eventManager())
            {
                return;
            }
            eventManager()->publish(PluginEvents::PlaylistPlayRequested,
                                     PlaylistPluginMessages::playRequestedPayload(songs, index));
        });
    }
    return true;
}

bool PlaylistPlugin::startPlugin()
{
    if (!m_page && !initialize())
    {
        return false;
    }

    if (eventManager())
    {
        eventManager()->subscribe(PluginEvents::PlaylistSelectMusic,
                                  IBaseEventBus::Subscription(this, SLOT(onSelectMusicRequested(QString,QVariantMap))));
        eventManager()->subscribe(PluginEvents::PlaylistImportedFiles,
                                  IBaseEventBus::Subscription(this, SLOT(onImportedFiles(QString,QVariantMap))));
    }
    return true;
}

bool PlaylistPlugin::stopPlugin()
{
    if (eventManager())
    {
        eventManager()->unsubscribeAll(this);
    }
    return true;
}

void PlaylistPlugin::cleanup()
{
    stopPlugin();
    if (m_page)
    {
        delete m_page;
        m_page = nullptr;
    }
}

QWidget* PlaylistPlugin::widget() const
{
    return m_page;
}

QString PlaylistPlugin::widgetTitle() const
{
    return QStringLiteral("歌单");
}

QIcon PlaylistPlugin::widgetIcon() const
{
    return QIcon(QStringLiteral(":/images/music.png"));
}

QString PlaylistPlugin::widgetIconStem() const
{
    return QStringLiteral("playlist");
}

void PlaylistPlugin::onSelectMusicRequested(const QString& eventType, const QVariantMap& data)
{
    Q_UNUSED(eventType);
    if (!m_page)
    {
        return;
    }
    m_page->selectPlaylistForMusic(PlaylistPluginMessages::musicFromSelectPayload(data));
}

void PlaylistPlugin::onImportedFiles(const QString& eventType, const QVariantMap& data)
{
    Q_UNUSED(eventType);
    if (!m_page)
    {
        return;
    }

    const int playlistId = PlaylistPluginMessages::playlistIdFromPayload(data);
    const QStringList paths = PlaylistPluginMessages::pathsFromImportPayload(data);
    if (playlistId > 0 && !paths.isEmpty())
    {
        m_page->addImportedMusicToPlaylist(paths, playlistId);
    }
}
