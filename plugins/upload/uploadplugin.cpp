#include "uploadplugin.h"

#include "interface/PluginEvents.h"
#include "interface/IUserSessionService.h"
#include "uploadmodulepage.h"

#include <QIcon>

namespace
{
inline const QString UploadPluginId = QStringLiteral("qt_music.upload");
}

UploadPlugin::UploadPlugin(QObject* parent)
    : QObject(parent)
    , m_core(nullptr)
{
}

UploadPlugin::~UploadPlugin()
{
    cleanup();
}

QString UploadPlugin::name() const { return QStringLiteral("上传音乐"); }
QString UploadPlugin::version() const { return QStringLiteral("0.1.0"); }
QString UploadPlugin::description() const { return QStringLiteral("QtMusic music upload plugin"); }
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
    if (m_page)
    {
        return true;
    }

    m_page = new UploadModulePage;
    connect(m_page, &UploadModulePage::backRequested,
            this, &UploadPlugin::requestClose);
    connect(m_page, &UploadModulePage::uploadCompleted, this, [this]() {
        if (eventManager())
        {
            eventManager()->publish(PluginEvents::MusicUploadCompleted,
                                    QVariantMap{{QStringLiteral("pluginId"), UploadPluginId}});
        }
    });
    applySession();
    return true;
}

bool UploadPlugin::startPlugin()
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
    }
    applySession();
    return true;
}

bool UploadPlugin::stopPlugin()
{
    if (eventManager())
    {
        eventManager()->unsubscribeAll(this);
    }
    return true;
}

void UploadPlugin::cleanup()
{
    stopPlugin();
    delete m_page.data();
    m_page = nullptr;
}

QWidget* UploadPlugin::widget() const { return m_page; }
QString UploadPlugin::widgetTitle() const { return QStringLiteral("上传音乐"); }
QIcon UploadPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/upload.png")); }
QString UploadPlugin::widgetIconStem() const { return QStringLiteral("upload"); }

void UploadPlugin::onSessionChanged(const QString& eventType,
                                    const QVariantMap& data)
{
    Q_UNUSED(eventType);
    Q_UNUSED(data);
    applySession();
}

void UploadPlugin::applySession()
{
    if (!m_page)
    {
        return;
    }

    IUserSessionService* session =
        m_core ? m_core->userSessionService() : nullptr;
    m_page->setCurrentUsername(session ? session->username() : QString());
    m_page->setAuthContext(session ? session->token() : QString(),
                           session ? session->userId() : QString());
}

void UploadPlugin::requestClose()
{
    if (eventManager())
    {
        eventManager()->publish(
            PluginEvents::PluginWidgetCloseRequested,
            QVariantMap{{QStringLiteral("pluginId"), UploadPluginId}});
    }
}
