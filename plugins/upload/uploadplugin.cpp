#include "uploadplugin.h"

#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include "uploadmodulepage.h"

#include <QIcon>

namespace
{
const QString PluginId = QStringLiteral("qt_music.upload");
}

UploadPlugin::UploadPlugin(QObject* parent) : QObject(parent) {}
UploadPlugin::~UploadPlugin() { cleanup(); }
QString UploadPlugin::name() const { return QStringLiteral("上传音乐"); }
QString UploadPlugin::version() const { return QStringLiteral("0.3.0"); }
QString UploadPlugin::description() const { return QStringLiteral("通过宿主能力上传音乐"); }
QString UploadPlugin::author() const { return QStringLiteral("QtMusic"); }
void UploadPlugin::setCore(IBasePlugin* core) { m_core = core; }
IBasePlugin* UploadPlugin::core() const { return m_core; }
QStringList UploadPlugin::dependencies() const { return {}; }
IBaseEventBus* UploadPlugin::eventManager() const { return m_core ? m_core->eventManager() : nullptr; }
IDatabaseManager* UploadPlugin::databaseManager() const { return m_core ? m_core->databaseManager() : nullptr; }
ILogManager* UploadPlugin::logManager() const { return m_core ? m_core->logManager() : nullptr; }
IHttpClientManager* UploadPlugin::httpClientManager() const { return m_core ? m_core->httpClientManager() : nullptr; }
IConfigManager* UploadPlugin::configManager() const { return m_core ? m_core->configManager() : nullptr; }
IThemeManager* UploadPlugin::themeManager() const { return m_core ? m_core->themeManager() : nullptr; }

bool UploadPlugin::initialize()
{
    if (m_page && m_serviceObject && m_tagServiceObject) return true;
    cleanup();
    auto* provider = dynamic_cast<IHostCapabilityProvider*>(m_core);
    m_serviceObject = provider
        ? provider->hostCapability(PluginCapabilities::MusicUpload)
        : nullptr;
    m_service = qobject_cast<IMusicUploadService*>(m_serviceObject.data());
    m_tagServiceObject = provider
        ? provider->hostCapability(PluginCapabilities::MusicTags)
        : nullptr;
    m_tagService = qobject_cast<IMusicTagService*>(m_tagServiceObject.data());
    if (!m_service || !m_tagService) return false;
    m_accountObject = provider->hostCapability(PluginCapabilities::AccountSession);
    m_account = qobject_cast<IAccountSessionService*>(m_accountObject.data());
    m_hasAccountCapability = m_account != nullptr;
    m_observationContext = new QObject(this);

    m_page = new UploadModulePage;
    m_page->setPolicy(m_service->policy());
    if (themeManager()) themeManager()->registerWidget(PluginId, m_page);
    connect(m_page, &UploadModulePage::backRequested,
            this, &UploadPlugin::requestClose);
    connect(m_page, &UploadModulePage::uploadRequested,
            this, [this](const QString& path) {
        if (m_started && m_serviceObject)
        {
            m_service->enqueue(path);
            render();
        }
    });
    connect(m_page, &UploadModulePage::cancelRequested,
            this, [this](const QString& taskId) {
        if (m_started && m_serviceObject) m_service->cancel(taskId);
    });
    connect(m_page, &UploadModulePage::tagSearchRequested,
            this, [this](const QString& query) {
        if (m_started && m_tagServiceObject) m_tagService->searchCanonical(query);
    });
    connect(m_page, &UploadModulePage::uploadTagProposalsRequested,
            this, [this](const QString& uploadId) {
        if (m_started && m_tagServiceObject) m_tagService->loadUploadProposals(uploadId);
    });
    connect(m_page, &UploadModulePage::tagProposalRequested,
            this, [this](const QString& uploadId, const QString& title,
                         MusicTagProminence prominence) {
        if (m_started && m_tagServiceObject) m_tagService->submitUploadProposal(
            uploadId, {}, title, prominence);
    });
    connect(m_page, &UploadModulePage::loginRequested, this, [this]() {
        if (m_started && eventManager()) eventManager()->publish(
            PluginEvents::PluginWidgetOpenRequested,
            {{QStringLiteral("capability"), PluginCapabilities::OnlineMusicSource}});
    });
    m_service->observe(m_observationContext, [this]() {
        if (m_started) render();
    });
    m_tagService->observe(m_observationContext, [this]() {
        if (m_started && m_page && m_tagServiceObject)
            m_page->renderTags(m_tagService->snapshot());
    });
    if (m_account)
    {
        m_account->observe(m_observationContext, [this]() {
            if (m_started) render();
        });
        connect(m_accountObject, &QObject::destroyed, m_observationContext, [this]() {
            m_account = nullptr;
            if (m_page) m_page->renderAccount({});
        });
    }
    render();
    return true;
}

bool UploadPlugin::startPlugin()
{
    if ((!m_page || !m_serviceObject || !m_tagServiceObject) && !initialize()) return false;
    m_started = true;
    m_page->setPolicy(m_service->policy());
    render();
    return true;
}

bool UploadPlugin::stopPlugin()
{
    m_started = false;
    return true;
}

void UploadPlugin::cleanup()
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
    m_account = nullptr;
    m_accountObject = nullptr;
    m_hasAccountCapability = false;
    m_notifiedUploadIds.clear();
}

QWidget* UploadPlugin::widget() const { return m_page; }
QString UploadPlugin::widgetTitle() const { return QStringLiteral("上传音乐"); }
QIcon UploadPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/upload.png")); }
QString UploadPlugin::widgetIconStem() const { return QStringLiteral("upload"); }

void UploadPlugin::render()
{
    if (!m_page || !m_serviceObject || !m_tagServiceObject) return;
    if (m_hasAccountCapability)
        m_page->renderAccount(m_accountObject && m_account
            ? m_account->snapshot() : AccountSessionSnapshot{});
    const QList<MusicUploadSnapshot> snapshots = m_service->tasks();
    m_page->renderTasks(snapshots);
    m_page->renderTags(m_tagService->snapshot());
    for (const MusicUploadSnapshot& snapshot : snapshots)
    {
        if (snapshot.state != QStringLiteral("pending_review")
            || snapshot.uploadId.isEmpty()
            || m_notifiedUploadIds.contains(snapshot.uploadId))
            continue;
        m_notifiedUploadIds.insert(snapshot.uploadId);
        if (eventManager())
        {
            eventManager()->publish(
                PluginEvents::MusicUploadCompleted,
                QVariantMap{{QStringLiteral("pluginId"), PluginId},
                            {QStringLiteral("uploadId"), snapshot.uploadId}});
        }
    }
}

void UploadPlugin::requestClose()
{
    if (eventManager())
    {
        eventManager()->publish(
            PluginEvents::PluginWidgetCloseRequested,
            QVariantMap{{QStringLiteral("pluginId"), PluginId}});
    }
}
