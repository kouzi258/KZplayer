#pragma once
#include "interface/IBasePlugin.h"
#include "interface/IPluginLifecycleParticipant.h"
#include <QPointer>
#include <QSet>

class IHostAssistantChat;

class DeepSeekVoicePlugin final : public QObject, public IBasePlugin, public IPluginLifecycleParticipant {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "deepseekvoiceplugin.json")
    Q_INTERFACES(IBasePlugin IPluginLifecycleParticipant)
public:
    explicit DeepSeekVoicePlugin(QObject* parent = nullptr);
    ~DeepSeekVoicePlugin() override;
    QString name() const override { return QStringLiteral("DeepSeek Voice"); }
    QString version() const override { return QStringLiteral("1.0.0"); }
    QString description() const override { return QStringLiteral("用本机元气声线朗读小汐的聊天回复。"); }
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
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer&) override;
    int pendingOperationCount() const override { return m_pending.size(); }
    void cancelPendingOperations() override;
    bool resumeAfterRollback() override;
private slots:
    void onStatus(const QString&, const QVariantMap& payload);
    void onConfigure(const QString&, const QVariantMap& payload);
private:
    IHostAssistantChat* chat() const;
    bool observe();
    void baseline();
    void readReplies();
    void speak(const QString& text);
    IBasePlugin* m_core = nullptr;
    QPointer<QObject> m_coreObject, m_chat;
    QMetaObject::Connection m_observation, m_destruction;
    QSet<QString> m_seen, m_pending;
    bool m_running = false, m_quiescing = false, m_auto = true, m_heartbeat = false;
    bool m_petActive = false;
    int m_volume = 80;
};
