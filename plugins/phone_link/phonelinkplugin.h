#pragma once
#include "interface/IBasePlugin.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/IPluginLifecycleParticipant.h"
#include <QPointer>
#include <QButtonGroup>
#include <QLabel>

class PhoneLinkServer;

class PhoneLinkPlugin final : public QObject, public IBasePlugin,
                                  public IPluginWidget, public IPluginWidgetPresentation, public IPluginLifecycleParticipant {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "phonelinkplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget IPluginWidgetPresentation IPluginLifecycleParticipant)
public:
    QString name() const override { return QStringLiteral("手机联动"); }
    QString version() const override { return QStringLiteral("1.0.0"); }
    QString description() const override { return QStringLiteral("在同一局域网中连接手机，遥控电脑或在手机上听歌"); }
    QString author() const override { return QStringLiteral("QtMusic"); }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin* core) override { m_core = core; }
    IBasePlugin* core() const override { return m_core; }
    IBaseEventBus* eventManager() const override { return m_core ? m_core->eventManager() : nullptr; }
    IDatabaseManager* databaseManager() const override { return m_core ? m_core->databaseManager() : nullptr; }
    ILogManager* logManager() const override { return m_core ? m_core->logManager() : nullptr; }
    IHttpClientManager* httpClientManager() const override { return m_core ? m_core->httpClientManager() : nullptr; }
    IConfigManager* configManager() const override { return m_core ? m_core->configManager() : nullptr; }
    IThemeManager* themeManager() const override { return m_core ? m_core->themeManager() : nullptr; }
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override;
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer&) override { return stopPlugin(); }
    bool resumeAfterRollback() override { return startPlugin(); }
    int pendingOperationCount() const override { return 0; }
    void cancelPendingOperations() override { stopPlugin(); }
    QWidget* widget() const override { return m_page.data(); }
    QString widgetTitle() const override { return name(); }
    QIcon widgetIcon() const override { return {}; }
    QString widgetIconStem() const override { return QStringLiteral("phone"); }
    ~PhoneLinkPlugin() override;
private:
    IBasePlugin* m_core = nullptr;
    QPointer<QWidget> m_page;
    PhoneLinkServer* m_server = nullptr;
};
