#include "mailboxplugin.h"

#include "interface/PluginEvents.h"
#include "interface/IUserSessionService.h"
#include "mailboxmodulepage.h"

#include <QIcon>

namespace
{
inline const QString MailboxPluginId = QStringLiteral("qt_music.mailbox");
}

MailboxPlugin::MailboxPlugin(QObject* parent)
    : QObject(parent)
    , m_core(nullptr)
{
}

MailboxPlugin::~MailboxPlugin()
{
    cleanup();
}

QString MailboxPlugin::name() const { return QStringLiteral("站内信"); }
QString MailboxPlugin::version() const { return QStringLiteral("0.1.0"); }
QString MailboxPlugin::description() const { return QStringLiteral("QtMusic mailbox plugin"); }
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
    if (m_page)
    {
        return true;
    }

    m_page = new MailboxModulePage;
    connect(m_page, &MailboxModulePage::backRequested,
            this, &MailboxPlugin::requestClose);
    applyRuntimeContext(false);
    return true;
}

bool MailboxPlugin::startPlugin()
{
    if (!m_page && !initialize())
    {
        return false;
    }
    if (eventManager())
    {
        eventManager()->subscribe(
            PluginEvents::UserSessionChanged,
            IBaseEventBus::Subscription(this, SLOT(onSessionChanged(QString,QVariantMap))));
        eventManager()->subscribe(
            PluginEvents::MusicUploadCompleted,
            IBaseEventBus::Subscription(this, SLOT(onUploadCompleted(QString,QVariantMap))));
    }
    applyRuntimeContext(true);
    return true;
}

bool MailboxPlugin::stopPlugin()
{
    if (eventManager())
    {
        eventManager()->unsubscribeAll(this);
    }
    return true;
}

void MailboxPlugin::cleanup()
{
    stopPlugin();
    delete m_page.data();
    m_page = nullptr;
}

QWidget* MailboxPlugin::widget() const { return m_page; }
QString MailboxPlugin::widgetTitle() const { return QStringLiteral("站内信"); }
QIcon MailboxPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/Email.png")); }
QString MailboxPlugin::widgetIconStem() const { return QStringLiteral("Email"); }

void MailboxPlugin::onSessionChanged(const QString& eventType,
                                     const QVariantMap& data)
{
    Q_UNUSED(eventType);
    Q_UNUSED(data);
    applyRuntimeContext(true);
}

void MailboxPlugin::onUploadCompleted(const QString& eventType,
                                      const QVariantMap& data)
{
    Q_UNUSED(eventType);
    Q_UNUSED(data);
    applyRuntimeContext(true);
}

void MailboxPlugin::applyRuntimeContext(bool refresh)
{
    if (!m_page)
    {
        return;
    }

    IUserSessionService* session =
        m_core ? m_core->userSessionService() : nullptr;
    const QString serverUrl = httpClientManager()
        ? httpClientManager()->serverUrl()
        : QString();
    m_page->setServerContext(serverUrl,
                             session ? session->token() : QString(),
                             session ? session->userId() : QString(),
                             session ? session->username() : QString());
    if (refresh && session && session->isLoggedIn())
    {
        m_page->refreshInbox();
    }
}

void MailboxPlugin::requestClose()
{
    if (eventManager())
    {
        eventManager()->publish(
            PluginEvents::PluginWidgetCloseRequested,
            QVariantMap{{QStringLiteral("pluginId"), MailboxPluginId}});
    }
}
