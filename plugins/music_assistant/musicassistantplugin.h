#pragma once

#include "interface/IBasePlugin.h"
#include "interface/IPluginLifecycleParticipant.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include <QPointer>

class CommandTerminalPanel;
class FeedbackTerminalPanel;
class MusicCommandClient;

class MusicAssistantPlugin final : public QObject, public IBasePlugin, public IPluginWidget,
                                   public IPluginWidgetPresentation, public IPluginLifecycleParticipant
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "musicassistantplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget IPluginWidgetPresentation IPluginLifecycleParticipant)
public:
    explicit MusicAssistantPlugin(QObject* parent = nullptr);
    ~MusicAssistantPlugin() override;
    QString name() const override { return QStringLiteral("音乐助手"); }
    QString version() const override { return QStringLiteral("0.1.0"); }
    QString description() const override { return QStringLiteral("用日常语言控制音乐，调用已启用的插件并查看执行结果。"); }
    QString author() const override { return QStringLiteral("QtMusic"); }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin* core) override;
    IBasePlugin* core() const override;
    IBaseEventBus* eventManager() const override;
    IDatabaseManager* databaseManager() const override;
    ILogManager* logManager() const override;
    IHttpClientManager* httpClientManager() const override;
    IConfigManager* configManager() const override;
    IThemeManager* themeManager() const override;
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override;
    QWidget* widget() const override;
    QString widgetTitle() const override { return name(); }
    QIcon widgetIcon() const override;
    QString widgetIconStem() const override { return QStringLiteral("assistant"); }
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer&) override;
    int pendingOperationCount() const override;
    void cancelPendingOperations() override;
    bool resumeAfterRollback() override;
private:
    bool createClient();
    void releaseClient();
    void buildPage();
    void refreshInput();
    void refreshChat();
    void collectChatFeedback(bool local);
    IBasePlugin* m_core = nullptr;
    QPointer<QObject> m_coreObject;
    QPointer<QWidget> m_page;
    QPointer<CommandTerminalPanel> m_command;
    QPointer<FeedbackTerminalPanel> m_feedback;
    QPointer<MusicCommandClient> m_client;
    QPointer<QObject> m_chat;
    quint64 m_chatCursor = 0;
    bool m_waitingForReply = false;
    bool m_running = false;
    bool m_quiescing = false;
};
