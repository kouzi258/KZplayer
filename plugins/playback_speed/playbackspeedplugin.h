#pragma once
#include "interface/IBasePlugin.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/IPluginMusicTools.h"
#include "interface/IPluginLifecycleParticipant.h"
#include <QPointer>
#include <QButtonGroup>
#include <QLabel>

class IPlaybackRate;

class PlaybackSpeedPlugin final : public QObject, public IBasePlugin, public IPluginMusicTools,
                                  public IPluginWidget, public IPluginWidgetPresentation, public IPluginLifecycleParticipant {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "playbackspeedplugin.json")
    Q_INTERFACES(IBasePlugin IPluginMusicTools IPluginWidget IPluginWidgetPresentation IPluginLifecycleParticipant)
public:
    QString name() const override { return QStringLiteral("音乐倍速"); }
    QString version() const override { return QStringLiteral("1.0.0"); }
    QString description() const override { return QStringLiteral("设置音乐播放倍率"); }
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
    bool beginQuiesce(const QDeadlineTimer&) override { m_quiescing = true; return true; }
    bool resumeAfterRollback() override { m_quiescing = false; return true; }
    int pendingOperationCount() const override { return 0; }
    void cancelPendingOperations() override {}
    QWidget* widget() const override { return m_page.data(); }
    QString widgetTitle() const override { return name(); }
    QIcon widgetIcon() const override { return {}; }
    QString widgetIconStem() const override { return QStringLiteral("speed"); }
    QByteArray toolReadme() const override;
    QJsonObject invokeTool(const QString&, const QJsonObject&, QString*) override;
private:
    IPlaybackRate* backend() const;
    void updateSelection();
    IBasePlugin* m_core = nullptr;
    QPointer<QObject> m_backend;
    QPointer<QWidget> m_page;
    QPointer<QButtonGroup> m_rates;
    QPointer<QLabel> m_value;
    QPointer<QLabel> m_status;
    bool m_running = false;
    bool m_quiescing = false;
};
