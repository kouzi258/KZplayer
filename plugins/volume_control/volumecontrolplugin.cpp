#include "interface/IBasePlugin.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/IHostMusicCommands.h"
#include "interface/IPluginLifecycleParticipant.h"
#include "interface/IPluginMusicTools.h"
#include "interface/PluginCapabilities.h"
#include "qtmusic_tool_readme.h"

// A declaration-only plugin. The host binds only pre-approved command names
// and schemas to its existing playback executor and state verification.
class VolumeControlPlugin final : public QObject,
                                  public IBasePlugin,
                                  public IPluginToolReadme,
                                  public IPluginLifecycleParticipant {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "volumecontrolplugin.json")
    Q_INTERFACES(IBasePlugin IPluginToolReadme IPluginLifecycleParticipant)
public:
    QString name() const override { return QStringLiteral("音量控制"); }
    QString version() const override { return QStringLiteral("1.0.0"); }
    QString author() const override { return QStringLiteral("QtMusic"); }
    QString description() const override { return QStringLiteral("用日常语言调节音量和静音。"); }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin *core) override { m_core = core; }
    IBasePlugin *core() const override { return m_core; }
    IBaseEventBus *eventManager() const override { return nullptr; }
    IDatabaseManager *databaseManager() const override { return nullptr; }
    ILogManager *logManager() const override { return nullptr; }
    IHttpClientManager *httpClientManager() const override { return nullptr; }
    IConfigManager *configManager() const override { return nullptr; }
    IThemeManager *themeManager() const override { return nullptr; }
    bool initialize() override {
        auto *host = dynamic_cast<IHostCapabilityProvider *>(m_core);
        return host &&
               qobject_cast<IHostMusicCommands *>(host->hostCapability(PluginCapabilities::MusicCommands));
    }
    bool startPlugin() override { return initialize(); }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
    bool canHotReload() const override { return true; }
    bool beginQuiesce(const QDeadlineTimer &) override { return true; }
    bool resumeAfterRollback() override { return true; }
    int pendingOperationCount() const override { return 0; }
    void cancelPendingOperations() override {}
    QByteArray toolReadme() const override { return QByteArray(qtMusicToolReadme); }

private:
    IBasePlugin *m_core = nullptr;
};
#include "volumecontrolplugin.moc"
