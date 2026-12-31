#pragma once

#include "interface/IBasePlugin.h"
#include "interface/IPluginMusicTools.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/IPluginLifecycleParticipant.h"
#include <QPointer>

class QLabel;
class VisualizerWidget;

class VisualizerPlugin final : public QObject, public IBasePlugin, public IPluginWidget, public IPluginMusicTools,
                               public IPluginWidgetPresentation, public IPluginLifecycleParticipant
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "visualizerplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget IPluginWidgetPresentation IPluginLifecycleParticipant IPluginMusicTools)
public:
    explicit VisualizerPlugin(QObject* parent = nullptr);
    ~VisualizerPlugin() override;
    QString name() const override { return QStringLiteral("音乐可视化"); }
    QString version() const override { return QStringLiteral("1.0.0"); }
    QString description() const override { return QStringLiteral("跟随音乐，观看频段能量与节拍光环。"); }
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
    QByteArray toolReadme() const override;
    QJsonObject invokeTool(const QString&, const QJsonObject&, QString*) override;
    QWidget* widget() const override;
    QString widgetTitle() const override { return name(); }
    QIcon widgetIcon() const override;
    QString widgetIconStem() const override { return QStringLiteral("spectrum"); }
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer&) override;
    int pendingOperationCount() const override { return 0; }
    void cancelPendingOperations() override;
    bool resumeAfterRollback() override;
protected:
    bool eventFilter(QObject*, QEvent*) override;
private slots:
    void onPlayback(const QString&, const QVariantMap&);
    void onAudio(const QString&, const QVariantMap&);
private:
    void buildPage();
    void updatePresentation();
    void refreshSubscription();
    void savePreference(const QString& key, const QVariant& value);
    IBasePlugin* m_core = nullptr;
    QPointer<QWidget> m_page;
    QPointer<VisualizerWidget> m_canvas;
    bool m_running = false;
    bool m_quiescing = false;
    bool m_playing = false;
    bool m_audioSubscribed = false;
    quint64 m_session = 0;
};
