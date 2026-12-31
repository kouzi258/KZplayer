#include "adminplugin.h"

#include "adminpage.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"

#include <QIcon>

namespace { const QString PluginId = QStringLiteral("qt_music.admin"); }

AdminPlugin::AdminPlugin(QObject* parent) : QObject(parent) {}
AdminPlugin::~AdminPlugin() { cleanup(); }
QString AdminPlugin::name() const { return QStringLiteral("服务器管理"); }
QString AdminPlugin::version() const { return QStringLiteral("0.3.0"); }
QString AdminPlugin::description() const { return QStringLiteral("管理自托管 QtMusic 服务器"); }
QString AdminPlugin::author() const { return QStringLiteral("QtMusic"); }
void AdminPlugin::setCore(IBasePlugin* core) { m_core = core; }
IBasePlugin* AdminPlugin::core() const { return m_core; }
QStringList AdminPlugin::dependencies() const { return {}; }
IBaseEventBus* AdminPlugin::eventManager() const { return m_core ? m_core->eventManager() : nullptr; }
IDatabaseManager* AdminPlugin::databaseManager() const { return m_core ? m_core->databaseManager() : nullptr; }
ILogManager* AdminPlugin::logManager() const { return m_core ? m_core->logManager() : nullptr; }
IHttpClientManager* AdminPlugin::httpClientManager() const { return m_core ? m_core->httpClientManager() : nullptr; }
IConfigManager* AdminPlugin::configManager() const { return m_core ? m_core->configManager() : nullptr; }
IThemeManager* AdminPlugin::themeManager() const { return m_core ? m_core->themeManager() : nullptr; }

bool AdminPlugin::initialize()
{
    if (m_page && m_serviceObject && m_tagServiceObject) return true;
    cleanup();
    auto* provider = dynamic_cast<IHostCapabilityProvider*>(m_core);
    m_serviceObject = provider
        ? provider->hostCapability(PluginCapabilities::ServerAdministration)
        : nullptr;
    m_service = qobject_cast<IServerAdministrationService*>(m_serviceObject.data());
    m_tagServiceObject = provider
        ? provider->hostCapability(PluginCapabilities::MusicTags)
        : nullptr;
    m_tagService = qobject_cast<IMusicTagService*>(m_tagServiceObject.data());
    if (!m_service || !m_tagService) return false;
    m_observationContext = new QObject(this);
    m_page = new AdminPage;
    if (themeManager()) themeManager()->registerWidget(PluginId, m_page);
    connect(m_page, &AdminPage::statusRequested, this, [this]() {
        if (canManage()) m_service->loadBootstrapStatus(m_service->snapshot().serverId);
    });
    connect(m_page, &AdminPage::usersRequested,
            this, [this]() { if (canManage()) m_service->loadUsers(); });
    connect(m_page, &AdminPage::createUserRequested,
            this, [this](const QString& username,
                         const QString& displayName,
                         const QString& password) {
        if (canManage()) m_service->createUser(username, displayName, password);
    });
    connect(m_page, &AdminPage::devicesRequested,
            this, [this]() { if (canManage()) m_service->loadDevices(); });
    connect(m_page, &AdminPage::revokeDeviceRequested,
            this, [this](const QString& deviceId) {
        if (canManage()) m_service->revokeDevice(deviceId);
    });
    connect(m_page, &AdminPage::uploadsRequested,
            this, [this]() { if (canManage()) m_service->loadPendingUploads(); });
    connect(m_page, &AdminPage::previewUploadRequested,
            this, [this](const QString& uploadId) {
        if (canManage()) m_service->previewUpload(uploadId);
    });
    connect(m_page, &AdminPage::approveUploadRequested,
            this, [this](const QString& uploadId, const QString& operationId) {
        if (canManage()) m_service->approveUpload(uploadId, operationId);
    });
    connect(m_page, &AdminPage::rejectUploadRequested,
            this, [this](const QString& uploadId, const QString& operationId,
                         const QString& reason) {
        if (canManage()) m_service->rejectUpload(uploadId, operationId, reason);
    });
    connect(m_page, &AdminPage::retryUploadRequested,
            this, [this](const QString& uploadId, const QString& operationId,
                         const QString& reason) {
        if (canManage()) m_service->retryUpload(uploadId, operationId, reason);
    });
    connect(m_page, &AdminPage::tagProposalsRequested,
            this, [this]() { if (canManage() && m_tagService->snapshot().canModerate
            && m_service->snapshot().capabilities.contains(QStringLiteral("tag-admin"))) m_tagService->loadPendingProposals(); });
    connect(m_page, &AdminPage::tagReviewRequested,
            this, [this](const QString& proposalId,
                         const MusicTagReviewDecision& decision) {
        if (canManage() && m_tagService->snapshot().canModerate
            && m_service->snapshot().capabilities.contains(QStringLiteral("tag-admin"))) m_tagService->reviewProposal(proposalId, decision);
    });
    m_service->observe(m_observationContext, [this]() { if (m_started) render(); });
    m_tagService->observe(m_observationContext, [this]() { if (m_started) render(); });
    connect(m_serviceObject, &QObject::destroyed, m_observationContext, [this]() {
        m_service = nullptr;
        render();
    });
    connect(m_tagServiceObject, &QObject::destroyed, m_observationContext, [this]() {
        m_tagService = nullptr;
        render();
    });
    render();
    return true;
}

bool AdminPlugin::startPlugin()
{
    if ((!m_page || !m_serviceObject || !m_tagServiceObject) && !initialize()) return false;
    m_started = true;
    render();
    return true;
}

bool AdminPlugin::stopPlugin()
{
    m_started = false;
    m_requestedServer.clear();
    m_tagsRequested = false;
    if (m_page)
    {
        m_page->render({});
        m_page->renderTags({}, false);
        m_page->setEnabled(false);
    }
    return true;
}

void AdminPlugin::cleanup()
{
    stopPlugin();
    delete m_observationContext;
    m_observationContext = nullptr;
    delete m_page;
    m_page = nullptr;
    m_service = nullptr;
    m_serviceObject = nullptr;
    m_tagService = nullptr;
    m_tagServiceObject = nullptr;
}

QWidget* AdminPlugin::widget() const { return m_page; }
QString AdminPlugin::widgetTitle() const { return QStringLiteral("服务器管理"); }
QIcon AdminPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/settings.png")); }
QString AdminPlugin::widgetIconStem() const { return QStringLiteral("settings"); }
bool AdminPlugin::canManage() const
{
    return m_started && m_serviceObject && m_tagServiceObject
        && m_service->snapshot().authorized;
}

void AdminPlugin::render()
{
    if (!m_page) return;
    ServerAdministrationSnapshot administration = m_serviceObject && m_service
        ? m_service->snapshot() : ServerAdministrationSnapshot{};
    if (!m_started) administration = {};
    const bool authorized = canManage();
    m_page->setEnabled(authorized);
    m_page->render(administration);
    m_page->renderTags(authorized ? m_tagService->snapshot() : MusicTagServiceSnapshot{},
        authorized && administration.capabilities.contains(QStringLiteral("tag-admin")));
    if (!authorized)
    {
        m_requestedServer.clear();
        m_tagsRequested = false;
        return;
    }
    if (m_requestedServer != administration.serverId)
    {
        m_requestedServer = administration.serverId;
        m_tagsRequested = false;
        if (!m_requestedServer.isEmpty()) m_service->loadBootstrapStatus(administration.serverId);
    }
    if (canManage() && !m_tagsRequested
        && m_service->snapshot().capabilities.contains(QStringLiteral("tag-admin"))
        && m_tagService->snapshot().canModerate)
    {
        m_tagsRequested = true;
        m_tagService->loadPendingProposals();
    }
}
