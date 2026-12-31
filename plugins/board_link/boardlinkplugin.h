#pragma once
#include "interface/IBasePlugin.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginWidgetPresentation.h"
#include "interface/IPluginMusicTools.h"
#include "interface/IAsyncPluginMusicTools.h"
#include "interface/IPluginLifecycleParticipant.h"
#include "lingxilink.h"
#include <QPointer>
#include <QJsonArray>
class IPhonePlayback;
class QLabel;
class QPushButton;
class QSlider;
class QComboBox;
class BoardFace;
class CardExport;
class BoardLinkPlugin final : public QObject,
                              public IBasePlugin,
                              public IPluginMusicTools,
                              public IAsyncPluginMusicTools,
                              public IPluginWidget,
                              public IPluginWidgetPresentation,
                              public IPluginLifecycleParticipant
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "boardlinkplugin.json")
    Q_INTERFACES(
        IBasePlugin IPluginMusicTools IAsyncPluginMusicTools IPluginWidget IPluginWidgetPresentation IPluginLifecycleParticipant)
  public:
    explicit BoardLinkPlugin(QIODevice* stream = nullptr) : m_link(stream) {}
    ~BoardLinkPlugin() override;
    QString name() const override { return QStringLiteral("灵犀音箱"); }
    QString version() const override { return QStringLiteral("1.0.0"); }
    QString description() const override { return QStringLiteral("桌面音箱与实体播放控制器"); }
    QString author() const override { return QStringLiteral("QtMusic"); }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin* core) override { m_core = core; }
    IBasePlugin* core() const override { return m_core; }
    IBaseEventBus* eventManager() const override { return m_core ? m_core->eventManager() : nullptr; }
    IDatabaseManager* databaseManager() const override
    {
        return m_core ? m_core->databaseManager() : nullptr;
    }
    ILogManager* logManager() const override { return m_core ? m_core->logManager() : nullptr; }
    IHttpClientManager* httpClientManager() const override
    {
        return m_core ? m_core->httpClientManager() : nullptr;
    }
    IConfigManager* configManager() const override { return m_core ? m_core->configManager() : nullptr; }
    IThemeManager* themeManager() const override { return m_core ? m_core->themeManager() : nullptr; }
    bool initialize() override;
    bool startPlugin() override;
    bool stopPlugin() override;
    void cleanup() override;
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer&) override;
    bool resumeAfterRollback() override { return startPlugin(); }
    int pendingOperationCount() const override;
    void cancelPendingOperations() override { stopPlugin(); }
    QWidget* widget() const override { return m_page.data(); }
    QString widgetTitle() const override { return name(); }
    QIcon widgetIcon() const override { return {}; }
    QString widgetIconStem() const override { return QStringLiteral("speaker"); }
    QByteArray toolReadme() const override;
    QJsonObject invokeTool(const QString&, const QJsonObject&, QString*) override;
    void invokeToolAsync(QObject*, const QString&, const QJsonObject&, Completion done) override;
  private slots:
    void onAudio(const QString&, const QVariantMap& frame);

  private:
    void makePage();
    void refresh();
    void bindVisualizer(bool on);
    void syncDesktop();
    void readTitles();
    void key(const QString&, int);
    void exportList();
    void act(const QString& suffix, const QJsonObject& args = {}, bool automatic = false);
    using Reply = LingxiLink::Reply;
    enum class Delivery { Deferred, Blocking };
    void callTool(QObject* operation, const QString& name, const QJsonObject& args, Completion done);
    void send(Delivery delivery, const QByteArray& frame, Reply done, int timeout = 640);
    void execute(Delivery delivery, const QString& op, const QJsonObject& args, Reply done);
    void transfer(Delivery delivery, bool toBoard, Reply done);
    void playOnBoard(Delivery delivery, const QString& id, const QString& boardId,
                     int volume, Reply done);
    void playOnPc(Delivery delivery, const QJsonObject& board, Reply done);
    QJsonObject describe(const QString& op, const QJsonObject& args, QJsonObject data, QString* error);
    IPhonePlayback* playback() const;
    IBasePlugin* m_core = nullptr;
    QPointer<QObject> m_host, m_library, m_toolOperation;
    QPointer<QWidget> m_page;
    LingxiLink m_link;
    QString m_pageAction;
    QTimer* m_volumeCommit = nullptr;
    bool m_volumeForPc = false;
    bool m_started = false, m_pollTitles = false, m_audio = false, m_autoRemote = false;
    QElapsedTimer m_lastMeter;
    QJsonArray m_titles;
    QString m_source;
    BoardFace* m_face = nullptr;
    CardExport* m_export = nullptr;
    QLabel *m_status = nullptr, *m_feedback = nullptr, *m_value = nullptr;
    QPushButton *m_mode = nullptr, *m_play = nullptr, *m_transfer = nullptr, *m_fetch = nullptr,
                *m_exportButton = nullptr;
    QComboBox *m_tracks = nullptr, *m_led = nullptr, *m_sleep = nullptr, *m_sources = nullptr,
              *m_loops = nullptr, *m_port = nullptr;
    QSlider* m_volume = nullptr;
    QWidget* m_controls = nullptr;
};
