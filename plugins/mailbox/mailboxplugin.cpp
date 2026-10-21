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
QString MailboxPlugin::version() const { return QStringLiteral("0.3.0"); }
QString MailboxPlugin::description() const { return QStringLiteral("管理账户站内信、未读通知与归档"); }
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
    if (m_page && m_serviceObject) return true;
    cleanup();
    auto* provider = dynamic_cast<IHostCapabilityProvider*>(m_core);
    m_serviceObject = provider
        ? provider->hostCapability(PluginCapabilities::UserDataSync)
        : nullptr;
    m_service = qobject_cast<IUserDataSyncService*>(m_serviceObject.data());
    if (!m_service) return false;
    m_accountObject = provider->hostCapability(PluginCapabilities::AccountSession);
    m_account = qobject_cast<IAccountSessionService*>(m_accountObject.data());
    m_hasAccountCapability = m_account != nullptr;
    m_observationContext = new QObject(this);

    m_page = new MailboxModulePage;
    if (themeManager()) themeManager()->registerWidget(PluginId, m_page);
    connect(m_page, &MailboxModulePage::refreshRequested, this, [this]() {
        if (!m_started || !m_serviceObject || !m_signedIn) return;
        m_actionError.clear();
        m_service->synchronize();
        render();
    });
    connect(m_page, &MailboxModulePage::markReadRequested,
            this, [this](const QString& messageId) {
        applyAction([this, messageId](QString* error) {
            return m_service->markInboxRead(messageId, error);
        });
    });
    connect(m_page, &MailboxModulePage::archiveRequested,
            this, [this](const QString& messageId) {
        applyAction([this, messageId](QString* error) {
            return m_service->archiveInboxMessage(messageId, error);
        });
    });
    connect(m_page, &MailboxModulePage::restoreRequested,
            this, [this](const QString& messageId) {
        applyAction([this, messageId](QString* error) {
            return m_service->restoreInboxMessage(messageId, error);
        });
    });
    connect(m_page, &MailboxModulePage::deleteRequested,
            this, [this](const QString& messageId) {
        applyAction([this, messageId](QString* error) {
            return m_service->deleteInboxMessage(messageId, error);
        });
    });
    connect(m_page, &MailboxModulePage::markAllReadRequested, this, [this]() {
        applyAction([this](QString* error) { return m_service->markAllInboxRead(error); });
    });
    connect(m_page, &MailboxModulePage::loginRequested,
            this, &MailboxPlugin::requestLogin);
    connect(m_page, &MailboxModulePage::backRequested,
            this, &MailboxPlugin::requestClose);
    m_service->observe(m_observationContext, [this]() {
        if (m_started) render();
    });
    connect(m_serviceObject, &QObject::destroyed, m_observationContext, [this]() {
        m_service = nullptr;
        render();
    });
    if (m_account)
    {
        m_account->observe(m_observationContext, [this]() {
            if (m_started) render();
        });
        connect(m_accountObject, &QObject::destroyed, m_observationContext, [this]() {
            m_account = nullptr;
            render();
        });
    }
    render();
    return true;
}

bool MailboxPlugin::startPlugin()
{
    if ((!m_page || !m_serviceObject) && !initialize()) return false;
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
    delete m_observationContext;
    m_observationContext = nullptr;
    delete m_page;
    m_page = nullptr;
    m_service = nullptr;
    m_serviceObject = nullptr;
    m_account = nullptr;
    m_accountObject = nullptr;
    m_actionError.clear();
    m_presentedAccountId.clear();
    m_hasAccountCapability = false;
    m_signedIn = false;
    m_projectionReady = false;
}

QWidget* MailboxPlugin::widget() const { return m_page; }
QString MailboxPlugin::widgetTitle() const { return QStringLiteral("站内信"); }
QIcon MailboxPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/Email.png")); }
QString MailboxPlugin::widgetIconStem() const { return QStringLiteral("Email"); }

void MailboxPlugin::render()
{
    if (!m_page) return;
    MailboxPageSnapshot page;
    page.signedIn = false;
    if (m_serviceObject && m_service)
    {
        const UserDataSyncSnapshot sync = m_service->snapshot();
        page.accountId = sync.accountId;
        page.signedIn = !sync.accountId.isEmpty();
        m_projectionReady = page.signedIn;
        if (m_hasAccountCapability)
        {
            const AccountSessionSnapshot account = m_accountObject && m_account
                ? m_account->snapshot() : AccountSessionSnapshot{};
            page.signedIn = !account.userId.isEmpty()
                && (account.state == AccountSessionState::SignedIn
                    || account.state == AccountSessionState::Refreshing
                    || account.state == AccountSessionState::Failed);
            page.authenticating = account.state == AccountSessionState::Authenticating;
            page.sessionNeedsAttention = account.state == AccountSessionState::Failed;
            page.sessionError = account.errorMessage;
            page.accountName = account.displayName;
            page.accountId = account.serverId + QLatin1Char('\n') + account.userId;
            m_projectionReady = page.signedIn && sync.accountId == account.userId;
        }
        if (m_projectionReady)
        {
            page.messages = m_service->inbox();
            page.archivedMessages = m_service->archivedInbox();
            page.pendingCount = sync.pendingCount;
            page.errorMessage = sync.errorMessage;
        }
        page.synchronizing = page.signedIn && sync.synchronizing;
    }
    else
    {
        m_projectionReady = false;
        page.sessionError = tr("站内信服务暂不可用，请重新打开站内信。");
    }
    if (m_presentedAccountId != page.accountId || m_signedIn != page.signedIn)
        m_actionError.clear();
    m_presentedAccountId = page.accountId;
    m_signedIn = page.signedIn;
    page.actionError = m_actionError;
    m_page->render(page);
}

void MailboxPlugin::applyAction(const std::function<bool(QString*)>& action)
{
    if (!m_started || !m_serviceObject || !m_signedIn || !m_projectionReady) return;
    m_actionError.clear();
    QString error;
    if (!action(&error))
        m_actionError = error.isEmpty() ? tr("操作未完成，请重试。") : error;
    render();
}

void MailboxPlugin::requestLogin()
{
    if (m_started && eventManager())
    {
        eventManager()->publish(PluginEvents::PluginWidgetOpenRequested,
            {{QStringLiteral("capability"), PluginCapabilities::OnlineMusicSource}});
    }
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
