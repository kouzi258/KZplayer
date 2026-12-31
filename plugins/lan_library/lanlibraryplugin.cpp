#include "lanlibraryplugin.h"

#include "interface/IHostCapabilityProvider.h"
#include "interface/ILanLibraryService.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include "interface/IAccountSessionService.h"
#include "interface/IMvLibraryService.h"
#include "lanlibrarypage.h"

#include <QIcon>

LanLibraryPlugin::LanLibraryPlugin(QObject* parent)
    : QObject(parent)
{
}

LanLibraryPlugin::~LanLibraryPlugin()
{
    cleanup();
}

QString LanLibraryPlugin::name() const
{
    return QStringLiteral("局域网音乐");
}

QString LanLibraryPlugin::version() const
{
    return QStringLiteral("0.2.0");
}

QString LanLibraryPlugin::description() const
{
    return QStringLiteral("发现、配对并浏览可信的 QtMusic 局域网服务器");
}

QString LanLibraryPlugin::author() const
{
    return QStringLiteral("QtMusic");
}

void LanLibraryPlugin::setCore(IBasePlugin* core)
{
    m_core = core;
}

IBasePlugin* LanLibraryPlugin::core() const
{
    return m_core;
}

QStringList LanLibraryPlugin::dependencies() const
{
    return {};
}

IBaseEventBus* LanLibraryPlugin::eventManager() const
{
    return m_core ? m_core->eventManager() : nullptr;
}

IDatabaseManager* LanLibraryPlugin::databaseManager() const
{
    return m_core ? m_core->databaseManager() : nullptr;
}

ILogManager* LanLibraryPlugin::logManager() const
{
    return m_core ? m_core->logManager() : nullptr;
}

IHttpClientManager* LanLibraryPlugin::httpClientManager() const
{
    return m_core ? m_core->httpClientManager() : nullptr;
}

IConfigManager* LanLibraryPlugin::configManager() const
{
    return m_core ? m_core->configManager() : nullptr;
}

IThemeManager* LanLibraryPlugin::themeManager() const
{
    return m_core ? m_core->themeManager() : nullptr;
}

IHostMediaActions* LanLibraryPlugin::hostMediaActions() const
{
    return m_core ? m_core->hostMediaActions() : nullptr;
}

bool LanLibraryPlugin::initialize()
{
    if (m_page)
    {
        return true;
    }
    auto* provider = dynamic_cast<IHostCapabilityProvider*>(m_core);
    QObject* capability = provider
        ? provider->hostCapability(PluginCapabilities::LanLibrary)
        : nullptr;
    m_service = qobject_cast<ILanLibraryService*>(capability);
    m_serviceObject = capability;
    if (!m_service || !hostMediaActions())
    {
        return false;
    }

    m_page = new LanLibraryPage(m_service);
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
    connect(m_page, &LanLibraryPage::mvRequested, this, [this](const QString& assetId) {
        if (m_acceptingRequests && eventManager()) eventManager()->publish(PluginEvents::MvPlaybackRequested, {{"assetId", assetId}});
    });
    m_accountObject = provider->hostCapability(PluginCapabilities::AccountSession);
    m_account = qobject_cast<IAccountSessionService*>(m_accountObject.data());
    const auto refreshRegistration = [this]() {
        if (m_page) m_page->setRegistrationAvailable(m_acceptingRequests
            && m_accountObject && m_account && m_account->canRegister(m_page->activeServerId()));
    };
    connect(m_page, &LanLibraryPage::accountServerChanged, this, refreshRegistration);
    if (m_account) m_account->observe(m_page, refreshRegistration);
    connect(m_page, &LanLibraryPage::accountRegistrationRequested, this,
            [this](const QString& serverId) {
        if (!m_acceptingRequests || !m_accountObject || !m_account
            || !m_account->canRegister(serverId) || !eventManager()) return;
        eventManager()->publish(PluginEvents::PluginWidgetOpenRequested,
            {{QStringLiteral("pluginId"), QStringLiteral("qt_music.online_music")}});
        eventManager()->publish(PluginEvents::AccountRegistrationRequested,
            {{QStringLiteral("serverId"), serverId}});
    });
    connect(m_page, &LanLibraryPage::accountLoginRequested, this, [this](const QString&) {
        if (m_acceptingRequests && eventManager())
            eventManager()->publish(PluginEvents::PluginWidgetOpenRequested,
                {{QStringLiteral("pluginId"), QStringLiteral("qt_music.online_music")}});
    });
    m_page->setAcceptingRequests(false);
    connect(m_page, &LanLibraryPage::playRequested,
            this, [this](const QList<HostMediaTrack>& tracks,
                         int startIndex) {
        if (!m_acceptingRequests || !m_serviceObject || !m_service->acceptingRequests()) return;
        QString error;
        if (!hostMediaActions()->playQueue(tracks, startIndex, &error))
        {
            if (ILogManager* logger = logManager())
            {
                logger->logWarning(name(), error);
            }
        }
    });
    connect(m_page, &LanLibraryPage::downloadRequested,
            this, [this](const HostMediaTrack& track) {
        if (!m_acceptingRequests || !m_serviceObject || !m_service->acceptingRequests()) return;
        QString error;
        if (!hostMediaActions()->download(track, &error))
        {
            if (ILogManager* logger = logManager())
            {
                logger->logWarning(name(), error);
            }
        }
    });
    connect(m_page, &LanLibraryPage::favoriteRequested,
            this, [this](const HostMediaTrack& track, bool favorite) {
        if (!m_acceptingRequests || !m_serviceObject || !m_service->acceptingRequests()) return;
        QString error;
        if (!hostMediaActions()->setFavoriteProjection(
                track, favorite, &error))
        {
            if (ILogManager* logger = logManager())
            {
                logger->logWarning(name(), error);
            }
        }
    });
    if (themeManager())
    {
        themeManager()->registerWidget(
            QStringLiteral("qt_music.lan_library"),
            m_page);
    }
    return true;
}

bool LanLibraryPlugin::startPlugin()
{
#if defined(QTMUSIC_LAN_TEST_FAIL_START) && QTMUSIC_LAN_TEST_FAIL_START
    return false;
#endif
    if (!m_page && !initialize())
    {
        return false;
    }
    if (!m_serviceObject) return false;
    if (m_quiescing) {
        m_service->resumeRequests(this);
        m_quiescing = false;
    }
    m_acceptingRequests = true;
    m_page->setAcceptingRequests(true);
    if (m_service)
    {
        m_service->startDiscovery();
    }
    return true;
}

bool LanLibraryPlugin::stopPlugin()
{
    m_acceptingRequests = false;
    if (m_page) m_page->setAcceptingRequests(false);
    if (!m_serviceObject) return true;
    if (!m_quiescing && !beginQuiesce(QDeadlineTimer(0))) return false;
    return pendingOperationCount() == 0;
}

bool LanLibraryPlugin::canHotReload() const
{
    return m_serviceObject && m_service && m_service->pendingOperationCount() >= 0;
}

bool LanLibraryPlugin::beginQuiesce(const QDeadlineTimer&)
{
    if (!canHotReload() || !m_service->suspendRequests(this)) return false;
    m_quiescing = true;
    m_acceptingRequests = false;
    if (m_page) m_page->setAcceptingRequests(false);
    return true;
}

int LanLibraryPlugin::pendingOperationCount() const
{
    if (!m_acceptingRequests && !m_quiescing) return 0;
    return m_serviceObject && m_service ? m_service->pendingOperationCount() : 0;
}

void LanLibraryPlugin::cancelPendingOperations()
{
    if (m_quiescing && m_serviceObject) m_service->cancelPendingOperations();
}

bool LanLibraryPlugin::resumeAfterRollback()
{
    if (!m_serviceObject || !m_page) return false;
    m_service->resumeRequests(this);
    m_quiescing = false;
    m_acceptingRequests = true;
    m_page->setAcceptingRequests(true);
    return true;
}

void LanLibraryPlugin::cleanup()
{
    m_acceptingRequests = false;
    m_accountObject = nullptr;
    m_account = nullptr;
    if (m_page)
    {
        delete m_page;
        m_page = nullptr;
    }
    if (m_serviceObject) m_service->resumeRequests(this);
    m_quiescing = false;
    m_service = nullptr;
    m_serviceObject = nullptr;
}

QWidget* LanLibraryPlugin::widget() const
{
    return m_page;
}

QString LanLibraryPlugin::widgetTitle() const
{
    return QStringLiteral("局域网音乐");
}

QIcon LanLibraryPlugin::widgetIcon() const
{
    return QIcon(QStringLiteral(":/images/music.png"));
}

QString LanLibraryPlugin::widgetIconStem() const
{
    return QStringLiteral("servers");
}
