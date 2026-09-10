#include "mailboxplugin.h"

#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include "mailboxmodulepage.h"

#include <QIcon>

namespace
{
const QString PluginId = QStringLiteral("qt_music.mailbox");
}

MailboxPlugin::MailboxPlugin(QObject* parent) : QObject(parent) {}
MailboxPlugin::~MailboxPlugin() { cleanup(); }
QString MailboxPlugin::name() const { return QStringLiteral("站内信"); }
QString MailboxPlugin::version() const { return QStringLiteral("0.2.0"); }
QString MailboxPlugin::description() const { return QStringLiteral("显示宿主同步的站内信"); }
QString MailboxPlugin::author() const { return QStringLiteral("QtMusic"); }
void MailboxPlugin::setCore(IBasePlugin* core) { m_core = core; }
IBasePlugin* MailboxPlugin::core() const { return m_core; }
QStringList MailboxPlugin::dependencies() const { return {}; }
IBaseEventBus* MailboxPlugin::eventManager() const { return m_core ? m_core->eventManager() : nullptr; }
IDatabaseManager* MailboxPlugin::databaseManager() const { return m_core ? m_core->databaseManager() : nullptr; }
ILogManager* MailboxPlugin::logManager() const { return m_core ? m_core->logManager() : nullptr; }
IHttpClientManager* MailboxPlugin::httpClientManager() const { return m_core ? m_core->httpClientManager() : nullptr; }
IConfigManager* MailboxPlugin::configManager() const { return m_core ? m_core->configManager() : nullptr; }
IThemeManager* MailboxPlugin::themeManager() const { return m_core ? m_core->themeManager() : nullptr; }

bool MailboxPlugin::initialize()
{
    if (m_page) return true;
    auto* provider = dynamic_cast<IHostCapabilityProvider*>(m_core);
    m_serviceObject = provider
        ? provider->hostCapability(PluginCapabilities::UserDataSync)
        : nullptr;
    m_service = qobject_cast<IUserDataSyncService*>(m_serviceObject.data());
    if (!m_service) return false;

    m_page = new MailboxModulePage;
    if (themeManager()) themeManager()->registerWidget(PluginId, m_page);
    connect(m_page, &MailboxModulePage::refreshRequested, this, [this]() {
        if (m_started) m_service->synchronize();
    });
    connect(m_page, &MailboxModulePage::markReadRequested,
            this, [this](const QString& messageId) {
        if (!m_started) return;
        QString error;
        if (!m_service->markInboxRead(messageId, &error)) render();
    });
    connect(m_page, &MailboxModulePage::archiveRequested,
            this, [this](const QString& messageId) {
        if (!m_started) return;
        QString error;
        if (!m_service->archiveInboxMessage(messageId, &error)) render();
    });
    connect(m_page, &MailboxModulePage::backRequested,
            this, &MailboxPlugin::requestClose);
    m_service->observe(this, [this]() {
        if (m_started) render();
    });
    render();
    return true;
}

bool MailboxPlugin::startPlugin()
{
    if (!m_page && !initialize()) return false;
    m_started = true;
    render();
    return true;
}

bool MailboxPlugin::stopPlugin()
{
    m_started = false;
    return true;
}

void MailboxPlugin::cleanup()
{
    stopPlugin();
    delete m_page;
    m_page = nullptr;
    m_service = nullptr;
    m_serviceObject = nullptr;
}

QWidget* MailboxPlugin::widget() const { return m_page; }
QString MailboxPlugin::widgetTitle() const { return QStringLiteral("站内信"); }
QIcon MailboxPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/Email.png")); }
QString MailboxPlugin::widgetIconStem() const { return QStringLiteral("Email"); }

void MailboxPlugin::render()
{
    if (!m_page || !m_service) return;
    const UserDataSyncSnapshot snapshot = m_service->snapshot();
    m_page->render(m_service->inbox(), snapshot.synchronizing,
                   snapshot.errorMessage);
}

void MailboxPlugin::requestClose()
{
    if (eventManager())
    {
        eventManager()->publish(
            PluginEvents::PluginWidgetCloseRequested,
            QVariantMap{{QStringLiteral("pluginId"), PluginId}});
    }
}
