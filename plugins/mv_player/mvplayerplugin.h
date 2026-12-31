#pragma once

#include "interface/IBasePlugin.h"
#include "interface/IPluginLifecycleParticipant.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/IMvPlayerService.h"
#include "interface/IPluginMusicTools.h"
#include <QPointer>

class MvPlayerPage;

class MvPlayerPlugin final : public QObject, public IBasePlugin,
                             public IPluginWidget, public IPluginWidgetPresentation,
                             public IPluginLifecycleParticipant, public IMvPlayerService, public IPluginToolReadme
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "mvplayerplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget IPluginWidgetPresentation IPluginLifecycleParticipant IMvPlayerService IPluginToolReadme)
public:
    explicit MvPlayerPlugin(QObject* parent = nullptr);
    QByteArray toolReadme() const override;
    ~MvPlayerPlugin() override;
    QString name() const override { return QStringLiteral("MV 播放器"); }
    QString version() const override { return QStringLiteral("1.1.0"); }
    QString description() const override { return QStringLiteral("使用 VLC 播放本地视频与服务器视频流。"); }
    QString author() const override { return QStringLiteral("QtMusic"); }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin* core) override { m_core = core; }
    IBasePlugin* core() const override { return m_core; }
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
    QString widgetIconStem() const override { return QStringLiteral("mv"); }
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer&) override;
    int pendingOperationCount() const override;
    void cancelPendingOperations() override;
    bool resumeAfterRollback() override;
    QJsonObject videoState() const override;
    bool executeVideoCommand(const QString& command, const QJsonObject& arguments,
                             QString* error = nullptr) override;
    QMetaObject::Connection observeVideo(QObject* context,
                                         std::function<void()> callback) override;
signals:
    void videoChanged();
private:
    void savePreference(const QString& key, const QVariant& value);
    IBasePlugin* m_core = nullptr;
    QPointer<MvPlayerPage> m_page;
    bool m_running = false;
    bool m_quiescing = false;
    quint64 m_controlRevision = 0;
    QString m_announcedSession;
    bool m_announcedActive = false;
};
