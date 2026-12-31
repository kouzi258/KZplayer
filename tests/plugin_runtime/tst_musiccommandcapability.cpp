#include "pluginmanager.h"
#include "pluginwidgethost.h"
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QSignalSpy>
#include "interface/IPlaybackRate.h"
#include "interface/IPlaybackBoundary.h"
#include "music_commands/musiccommandclient.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "music_commands/musiccommandruntime.h"
#include "music_assistant/assistantchatruntime.h"
#include "music_commands/videocommandexecutor.h"
#include "interface/IMvPlayerService.h"
#include "plugincorepaths.h"
#include <QTest>
#include <QFile>
#include <QScopeGuard>
#include <QPointer>

#include "commandcapabilityhost.h"
class TrackBoundary final : public QObject, public IPlaybackBoundary {
    Q_OBJECT
    Q_INTERFACES(IPlaybackBoundary)
public:
    QPointer<QObject> owner;
    bool armEndStop(QObject* o) override { owner = o; return true; }
    bool endStopArmed(const QObject* o) const override { return o && o == owner; }
    void cancelEndStop(QObject* o) override { if (o == owner) owner.clear(); }
};

class TimerExecutor final : public MusicCommandExecutor {
public:
    QStringList calls;
    QString contextKey() const override { return "account"; }
    qint64 controlRevision() const override { return 1; }
    void execute(QObject*, QObject*, const MusicCommandRequest& r, Completion done) override {
        calls << r.command;
        if (r.command == "playlist.list") {
            QJsonArray found;
            if (r.arguments.value("name") == "晚风") found.append(QJsonObject{{"name","晚风"},{"playlistRef","pl_1"}});
            done("succeeded","OK",{{"playlists",found}});
        } else if (r.command == "play" && r.arguments.value("playlistRef") != "pl_1")
            done("failed","UNKNOWN_REFERENCE",{});
        else done("succeeded","OK",{{"state","playing"}});
    }
};
class MusicCommandCapabilityTest : public QObject {
    Q_OBJECT
private slots:
    void volumeBindingIsAvailableOnlyWhileItsProviderIsRunning() {
        TimerExecutor music;
        CommandCapabilityHost host;
        host.runtime.setExecutor(&music);
        host.runtime.requirePluginBindings();
        PluginManager manager;
        manager.setCorePlugin(&host);
        manager.setHotReloadEnabled(false);
        connect(&manager, &PluginManager::activeToolProviderChanged, &host.runtime,
                &MusicCommandRuntime::setPluginTools);
        AssistantModelConfig offline;
        offline.keyReader = [] { return QString(); };
        AssistantChatRuntime chat(&host.runtime, ":memory:", true, {}, nullptr, offline);
        const auto id = QStringLiteral("qt_music.volume_control");
        QVERIFY(!chat.availableTools().contains("volume.set"));
        QVERIFY(!chat.sendMessage("音量调到三十"));
        QString error;
        QVERIFY2(manager.loadPlugin(QString::fromUtf8(QTMUSIC_VOLUME_PLUGIN_PATH), &error), qPrintable(error));
        QCOMPARE(chat.availableTools().count("volume.set"), 1);
        QVERIFY(chat.sendMessage("音量调到三十"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 1200);
        QCOMPARE(music.calls, QStringList{"volume.set"});
        QVERIFY(chat.sendMessage("音量调到五十"));
        QVERIFY(manager.stopPlugin(id, &error));
        QVERIFY(manager.startPlugin(id, &error));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 1200);
        QCOMPARE(music.calls.size(), 1);
        QVERIFY(manager.unloadPlugin(id, &error));
        QVERIFY(!chat.availableTools().contains("mute.set"));
        QObject caller;
        MusicCommandRequest request;
        request.command = "volume.set";
        request.arguments = {{"value",15}};
        request.requestId = request.turnId = "late";
        QVERIFY(host.runtime.submit(&caller, request));
        QTRY_COMPARE(host.runtime.readFeedback(&caller,0).events.size(),2);
        QCOMPARE(host.runtime.readFeedback(&caller,0).events.last().code,"PLUGIN_TOOL_UNAVAILABLE");
        QCOMPARE(music.calls.size(), 1);
    }
    void scheduledCommandsAreOwnedByTheLoadedTimer() {
        TrackBoundary boundary;
        TimerExecutor music;
        CommandCapabilityHost host;
        host.runtime.setExecutor(&music);
        host.extraCapabilities.insert(PluginCapabilities::PlaybackBoundary, &boundary);
        PluginManager manager;
        manager.setCorePlugin(&host);
        manager.setHotReloadEnabled(false);
        connect(&manager, &PluginManager::activeToolProviderChanged, &host.runtime,
                &MusicCommandRuntime::setPluginTools);
        QString error;
        const auto id = QStringLiteral("qt_music.sleep_timer");
        AssistantModelConfig offline;
        offline.keyReader = [] { return QString(); };
        AssistantChatRuntime chat(&host.runtime, ":memory:", true, {}, nullptr, offline);
        QVERIFY(!chat.sendMessage("播完这首就停"));
        QVERIFY2(manager.loadPlugin(QString::fromUtf8(QTMUSIC_TIMER_PLUGIN_PATH), &error), qPrintable(error));
        auto ask = [&](const QString& words) {
            if (!chat.sendMessage(words, &error)) return error;
            QDeadlineTimer deadline(1500);
            while (chat.chatState().value("busy").toBool() && !deadline.hasExpired()) QTest::qWait(2);
            return chat.history().last().toObject().value("reply").toString();
        };
        QVERIFY(ask("播完这首就停").contains("播完"));
        QVERIFY(boundary.owner);
        QVERIFY(ask("十分钟后暂停").contains("暂停"));
        QVERIFY(ask("一刻钟后暂停").contains("15 分钟"));
        QVERIFY(ask("十分钟之后帮我暂停").contains("10 分钟"));
        QVERIFY(ask("定时还有多久").contains("10 分钟"));
        QVERIFY(!boundary.owner);
        QVERIFY(ask("还有多久暂停").contains("分钟"));
        QVERIFY(ask("取消定时").contains("取消"));
        QVERIFY(ask("一秒后暂停").contains("暂停"));
        QTRY_VERIFY_WITH_TIMEOUT(music.calls.contains("pause"), 2500);
        QVERIFY(ask("晚上八点播放歌单《晚风》").contains("20:00"));
        QVERIFY(ask("一秒后播放歌单《晚风》").contains("晚风"));
        QTRY_VERIFY_WITH_TIMEOUT(music.calls.contains("play"), 2500);
        QVERIFY(ask("播完这首就停").contains("播完"));
        QVERIFY(ask("明天的定时是什么意思").contains("TalkModel"));
        QVERIFY2(manager.stopPlugin(id, &error), qPrintable(error));
        QVERIFY(!boundary.owner);
        QVERIFY(!chat.sendMessage("十分钟后暂停"));
        QVERIFY2(manager.startPlugin(id, &error), qPrintable(error));
        QVERIFY(ask("定时状态").contains("没有"));
        QVERIFY(ask("一秒后暂停").contains("暂停"));
        QVERIFY2(manager.unloadPlugin(id, &error), qPrintable(error));
        QTest::qWait(1100);
        QCOMPARE(music.calls.count("pause"), 1);
    }
    void speedToolsFollowRealPluginLifetime() {
        CommandCapabilityHost host;
        QStackedWidget stack;
        QWidget navigation;
        QVBoxLayout layout(&navigation);
        PluginWidgetHost pages(&stack);
        pages.registerNavigationTarget(PluginNavigationPlacement::MyMusic, &navigation, &layout);
        PluginManager manager;
        manager.setHotReloadEnabled(false);
        manager.setWidgetHost(&pages);
        manager.setCorePlugin(&host);
        connect(&manager, &PluginManager::activeToolProviderChanged, &host.runtime,
                &MusicCommandRuntime::setPluginTools);
        const QString id = QStringLiteral("qt_music.playback_speed");
        const auto readme = [&] {
            QFile file(host.runtime.catalogReadmePath());
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        QString error;
        QVERIFY(!readme().contains("plugin.speed.set"));
        QVERIFY2(manager.loadPlugin(QString::fromUtf8(QTMUSIC_SPEED_PLUGIN_PATH), &error), qPrintable(error));
        QVERIFY(readme().contains("plugin.speed.set"));
        AssistantModelConfig offline;
        offline.keyReader = [] { return QString(); };
        AssistantChatRuntime chat(&host.runtime, ":memory:", true, {}, nullptr, offline);
        QVERIFY(chat.sendMessage("这首歌用一倍半播放，然后查询状态"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 1200);
        QCOMPARE(host.rate, 1.5);
        QVERIFY(chat.history().last().toObject().value("reply").toString().contains("1.5"));
        QVERIFY(chat.sendMessage("播放速度慢一点"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(host.rate, 1.25);
        QVERIFY(chat.sendMessage("用2倍速播放这首歌，再快一点"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(host.rate, 2.0);
        QVERIFY(chat.sendMessage("慢一点，再慢一点"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(host.rate, 1.5);
        QVERIFY(chat.sendMessage("恢复原速"));
        QTRY_COMPARE(host.rate, 1.0);
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        MusicCommandClient terminal(&host.runtime);
        QVERIFY(terminal.submitText(QStringLiteral("/plugin.speed.set {\"rate\":1.5}")));
        QTRY_COMPARE(host.rate, 1.5);
        QVERIFY(!terminal.submitText(QStringLiteral("/plugin.speed.set {\"rate\":9}")));
        QObject owner;
        MusicCommandRequest late;
        late.command = QStringLiteral("plugin.speed.set");
        late.turnId = "speed-test"; late.requestId = "pending";
        late.arguments = {{"rate", 2.0}};
        QVERIFY(chat.sendMessage("先查询状态，再调成双倍速"));
        QVERIFY(host.runtime.submit(&owner, late));
        QVERIFY2(manager.stopPlugin(id, &error), qPrintable(error));
        QCOMPARE(host.rate, 1.0);
        QVERIFY(!readme().contains("plugin.speed."));
        QVERIFY2(manager.startPlugin(id, &error), qPrintable(error));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 1200);
        QVERIFY(chat.history().last().toObject().value("reply").toString().contains("停用"));
        QTRY_COMPARE(host.runtime.readFeedback(&owner, 0).events.size(), 2);
        QCOMPARE(host.runtime.readFeedback(&owner, 0).events.last().code, QString("PLUGIN_TOOL_UNAVAILABLE"));
        QCOMPARE(host.rate, 1.0);
        const auto original = manager.pluginInfo(id);
        QVERIFY(pages.commitGeneration(id, original.activeGeneration, manager.pluginWidget(id), original.navigationPlacement));
        QVERIFY(terminal.submitText(QStringLiteral("/plugin.speed.set {\"rate\":1.75}")));
        QTRY_COMPARE(host.rate, 1.75);
        QSignalSpy finished(&manager, &PluginManager::reloadFinished);
        late.requestId = "reload-pending";
        QVERIFY(host.runtime.submit(&owner, late));
        QVERIFY2(manager.requestReload(id, &error), qPrintable(error));
        QVERIFY(!readme().contains("plugin.speed.set"));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
        QVERIFY2(finished.first()[1].toBool(), qPrintable(finished.first()[2].toString()));
        QVERIFY(readme().contains("plugin.speed.set"));
        QTRY_COMPARE(host.runtime.readFeedback(&owner, 0).events.size(), 4);
        QCOMPARE(host.runtime.readFeedback(&owner, 0).events.last().code, QString("PLUGIN_TOOL_UNAVAILABLE"));
        QCOMPARE(host.rate, 1.75);
        pages.unmount(id);
        QVERIFY2(manager.unloadPlugin(id, &error), qPrintable(error));
        QVERIFY(!readme().contains("plugin.speed."));
        QVERIFY(!terminal.submitText(QStringLiteral("/plugin.speed.get")));
        QVERIFY(!chat.sendMessage("这首歌用一倍半播放"));
    }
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
