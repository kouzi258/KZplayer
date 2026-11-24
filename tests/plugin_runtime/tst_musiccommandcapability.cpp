#include "pluginmanager.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "music_commands/musiccommandruntime.h"
#include "music_commands/videocommandexecutor.h"
#include "interface/IMvPlayerService.h"
#include "plugincorepaths.h"
#include <QTest>
#include <QFile>
#include <QScopeGuard>
#include <QPointer>

class CommandCapabilityHost : public QObject, public IBasePlugin, public IHostCapabilityProvider {
    Q_OBJECT
    Q_INTERFACES(IBasePlugin IHostCapabilityProvider)
public:
    MusicCommandRuntime runtime{[] {return QJsonObject{{"state", "paused"}};}};
    bool expose = true;
    QObject* hostCapability(const QString& name) const override {
        return expose && name == PluginCapabilities::MusicCommands ? const_cast<MusicCommandRuntime*>(&runtime) : nullptr;
    }
    QString name() const override {return {};}
    QString version() const override {return {};}
    QString description() const override {return {};}
    QString author() const override {return {};}
    QStringList dependencies() const override {return {};}
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override {return nullptr;}
    IBaseEventBus* eventManager() const override {return nullptr;}
    IConfigManager* configManager() const override {return nullptr;}
    IDatabaseManager* databaseManager() const override {return nullptr;}
    ILogManager* logManager() const override {return nullptr;}
    IHttpClientManager* httpClientManager() const override {return nullptr;}
    IThemeManager* themeManager() const override {return nullptr;}
    bool initialize() override {return true;}
    bool startPlugin() override {return true;}
    bool stopPlugin() override {return true;}
    void cleanup() override {}
};
class MusicCommandCapabilityTest : public QObject {
    Q_OBJECT
private slots:
#ifdef QTMUSIC_MV_PLAYER_PLUGIN_PATH
    void videoCommandsResolveOnlyStartedGeneration() {
        PluginManager manager;
        manager.setHotReloadEnabled(false);
        const QString id = "qt_music.mv_player";
        const auto provider = [&]() -> QObject* {
            return manager.pluginCapability(PluginCapabilities::MvPlayer, ">=1.0.0 <2.0.0");
        };
        QVERIFY(!provider());
        QString error;
        QVERIFY2(manager.loadPlugin(QString::fromUtf8(QTMUSIC_MV_PLAYER_PLUGIN_PATH), &error), qPrintable(error));
        QVERIFY2(manager.startPlugin(id, &error), qPrintable(error));
        QPointer<QObject> original(provider());
        QVERIFY(original);
        QVERIFY(qobject_cast<IMvPlayerService*>(original));
        QVERIFY(!manager.pluginCapability(PluginCapabilities::MvPlayer, ">=2.0.0 <3.0.0"));
        int shows = 0;
        VideoCommandExecutor executor(provider, [&] { ++shows; });
        MusicCommandRuntime runtime([] { return QJsonObject{{"state", "playing"}}; });
        runtime.setVideoExecutor(&executor);
        QObject owner;
        auto submit = [&](const QString& requestId, const QString& command) {
            MusicCommandRequest request;
            request.requestId = requestId; request.turnId = "video-integration"; request.command = command;
            return runtime.submit(&owner, request);
        };
        QVERIFY(submit("status", "video.status"));
        QTRY_COMPARE(runtime.readFeedback(&owner, 0).events.size(), 2);
        QCOMPARE(runtime.readFeedback(&owner, 0).events.last().data.value("state").toString(), QString("idle"));
        QVERIFY(submit("chooser", "video.open"));
        QTRY_COMPARE(runtime.readFeedback(&owner, 0).events.size(), 4);
        QCOMPARE(runtime.readFeedback(&owner, 0).events.last().code, QString("DIALOG_OPENED"));
        QCOMPARE(shows, 1);
        QVERIFY2(manager.stopPlugin(id, &error), qPrintable(error));
        QVERIFY(!provider());
        QVERIFY(submit("disabled", "video.resume"));
        QTRY_COMPARE(runtime.readFeedback(&owner, 0).events.size(), 6);
        QCOMPARE(runtime.readFeedback(&owner, 0).events.last().code, QString("VIDEO_UNAVAILABLE"));
        QVERIFY2(manager.startPlugin(id, &error), qPrintable(error));
        QCOMPARE(provider(), original.data());
        QVERIFY2(manager.unloadPlugin(id, &error), qPrintable(error));
        QVERIFY(original.isNull());
        QVERIFY(!provider());
    }
#endif
    void registersVersionAndStartsRealDependent() {
        QFile stateFile(PluginCorePaths::pluginStateFilePath());
        const bool existed = stateFile.exists();
        QByteArray previous;
        if (existed) {
            QVERIFY(stateFile.open(QIODevice::ReadOnly));
            previous = stateFile.readAll();
            stateFile.close();
            QVERIFY(stateFile.remove());
        }
        const auto restoreState = qScopeGuard([&] {
            if (existed && stateFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                stateFile.write(previous);
                stateFile.close();
            } else if (!existed) stateFile.remove();
        });
        CommandCapabilityHost host;
        PluginManager manager;
        manager.setHotReloadEnabled(false);
        manager.setCorePlugin(&host);
        QString error;
        QVERIFY(!manager.loadPlugin(QString::fromUtf8(QTMUSIC_MUSIC_ASSISTANT_PLUGIN_PATH), &error));
        QCOMPARE(manager.pluginInfo(QStringLiteral("qt_music.music_assistant")).state, PluginManager::PluginState::Disabled);
        QVERIFY2(manager.enablePlugin(QStringLiteral("qt_music.music_assistant"), &error), qPrintable(error));
        QVERIFY2(manager.startPlugin(QStringLiteral("qt_music.music_assistant"), &error), qPrintable(error));
        QVERIFY(manager.pluginInfo(QStringLiteral("qt_music.music_assistant")).resolvedCapabilities.join(' ').contains(QStringLiteral("qt_music.host@1.0.0")));
        QVERIFY2(manager.unloadPlugin(QStringLiteral("qt_music.music_assistant"), &error), qPrintable(error));
        host.expose = false;
        manager.setCorePlugin(&host);
        // Host provisions are separate from pluginIdForCapability's UI lookup.
        // Starting the real dependent proves the versioned registry binding.
        QVERIFY(!manager.loadPlugin(QString::fromUtf8(QTMUSIC_MUSIC_ASSISTANT_PLUGIN_PATH), &error)
                || !manager.startPlugin(QStringLiteral("qt_music.music_assistant"), &error));
        QVERIFY(!error.isEmpty());
    }
};
QTEST_MAIN(MusicCommandCapabilityTest)
#include "tst_musiccommandcapability.moc"
