#include "interface/IBasePlugin.h"
#include "interface/IPluginLifecycleParticipant.h"
#include "interface/IPluginWidget.h"
#include <QObject>
#include <QPointer>

class TransactionPlugin final : public QObject, public IBasePlugin,
                                public IPluginLifecycleParticipant,
                                public IPluginWidget
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE FIXTURE_METADATA)
    Q_INTERFACES(IBasePlugin IPluginLifecycleParticipant IPluginWidget)
public:
    QString name() const override { return "Transaction fixture"; }
    QString version() const override { return FIXTURE_VERSION; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin* core) override { m_core = core; }
    IBasePlugin* core() const override { return m_core; }
    IBaseEventBus* eventManager() const override { return nullptr; }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IConfigManager* configManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return nullptr; }
    bool initialize() override
    {
        m_page = new QWidget;
        m_page->setObjectName(version());
        return !FIXTURE_FAIL_INIT;
    }
    bool startPlugin() override { return !FIXTURE_FAIL_START; }
    bool stopPlugin() override { return true; }
    void cleanup() override { delete m_page.data(); }
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer&) override { return true; }
    int pendingOperationCount() const override
    {
        return m_page ? m_page->property("pending").toInt() : 0;
    }
    void cancelPendingOperations() override {}
    bool resumeAfterRollback() override { return true; }
    QWidget* widget() const override { return m_page; }
    QString widgetTitle() const override { return version(); }
    QIcon widgetIcon() const override { return {}; }
private:
    IBasePlugin* m_core = nullptr;
    QPointer<QWidget> m_page;
};

#include "transactionplugin.moc"
