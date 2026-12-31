// Opt-in integration: actual VLC decoder, desktop bridge, plugin, assistant and USB board.
#include "interface/IPluginMusicTools.h"
#include "interface/PluginEvents.h"
#include "musiclist.h"
#include "phoneplaybackbridge.h"
#include "playbackcoordinator.h"
#include "playbackqueuemapper.h"
#include "tests/assistant_voice/testvoicebus.h"
#include "tests/music_assistant/assistantfixtures.h"
#include "tests/plugin_runtime/commandcapabilityhost.h"
#include "vlcplaybackbackend.h"
#include <QDir>
#include <QPluginLoader>
#include <QScopeGuard>
#include <QTest>

class PlaybackBoardHost final : public CommandCapabilityHost
{
  public:
    mutable TestVoiceBus bus;
    IBaseEventBus* eventManager() const override { return &bus; }
};
class BoardPlaybackTest final : public QObject
{
    Q_OBJECT
  private slots:
    void roundTrip()
    {
        if (!qEnvironmentVariableIsSet("QTMUSIC_LINGXI_TEST"))
            QSKIP("Requires provisioned board and verified local copies");
        const auto root = QCoreApplication::applicationDirPath();
        qputenv("VLC_PLUGIN_PATH", QDir(root).filePath("plugins").toUtf8());
        qputenv("VLC_AOUT", "dummy");
        MusicList library;
        Music song;
        song.setMusicId("local-round-trip");
        song.setMusicName(QStringLiteral("2002年的第一场雪"));
        song.setMusicDuration(254000);
        const auto path = QDir(root).filePath(QStringLiteral("musics/2002年的第一场雪 - 刀郎.mp3"));
        QVERIFY(QFileInfo::exists(path));
        song.setMusicUrl(QUrl::fromLocalFile(path));
        library.append(song);
        DefaultMediaSourceResolver resolver;
        VlcPlaybackBackend backend;
        PlaybackCoordinator player(&resolver, &backend);
        player.setVolume(0);
        player.setMuted(true);
        PhonePlaybackBridge bridge(library, &player, nullptr);
        FakeNetwork network;
        PlaybackBoardHost host;
        host.extraCapabilities.insert(PluginCapabilities::PhonePlayback, &bridge);
        QPluginLoader loader(QString::fromUtf8(QTMUSIC_BOARD_PLUGIN_PATH));
        auto* plugin = qobject_cast<IBasePlugin*>(loader.instance());
        auto* tools = qobject_cast<IPluginMusicTools*>(loader.instance());
        QVERIFY2(plugin && tools, qPrintable(loader.errorString()));
        auto cfg = config();
        cfg.keyReader = [] { return QString(); };
        cfg.turnTimeoutMs = 10000;
        AssistantChatRuntime chat(
            &host.runtime, ":memory:", true, [&] { return player.snapshot().controlRevision; }, nullptr,
            cfg, &network);
        plugin->setCore(&host);
        auto call = [&](const QString& op, const QJsonObject& args = QJsonObject()) {
            QString code;
            auto data = tools->invokeTool("plugin.board." + op, args, &code);
            if (!code.isEmpty())
                data.insert("failure", code);
            return data;
        };
        const auto cleanup = qScopeGuard([&] {
            host.runtime.setPluginTools("qt_music.board_link", nullptr);
            player.stop();
            call("mode", {{"target", "board"}});
            call("transport", {{"action", "pause"}});
            call("sleep", {{"minutes", 0}});
            call("volume", {{"level", 20}});
            plugin->cleanup();
            plugin->setCore(nullptr);
        });
        QVERIFY(plugin->initialize());
        QVERIFY(plugin->startPlugin());
        host.runtime.setPluginTools("qt_music.board_link", loader.instance());
        player.restoreQueue({PlaybackQueueMapper::fromMusic(song)}, 0, 62000);
        player.play();
        QTRY_VERIFY_WITH_TIMEOUT(player.snapshot().status == PlaybackStatus::Playing &&
                                     player.snapshot().positionMs >= 61000,
                                 8000);
        QTRY_VERIFY_WITH_TIMEOUT(call("status").value("mode") == "pc", 9000);
        QTRY_COMPARE_WITH_TIMEOUT(host.bus.subscriberCount(PluginEvents::MusicAudioFrame), 1, 3000);
        host.bus.publish(PluginEvents::MusicAudioFrame,
                         {{"rms", 0.27}, {"peak", 0.44}, {"beat", 0.9}, {"confidence", 1.0}});
        auto meter = call("status");
        QVERIFY(meter.value("peak").toInt() > 40);
        QCOMPARE(call("volume", {{"level", 0}}).value("localVolume").toInt(-1), 0);
        const auto before = player.snapshot().positionMs;
        QString why;
        QVERIFY2(chat.sendMessage("把这首歌接到灵犀音箱，音量调到零，半小时后关掉", &why), qPrintable(why));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 8000);
        const auto note = chat.history().last().toObject().value("reply").toString();
        auto board = call("status");
        QVERIFY2(board.value("mode") == "local" && board.value("playing").toInt(), qPrintable(note));
        QCOMPARE(host.bus.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        QVERIFY(!player.isPlaybackRequested());
        QVERIFY(board.value("sleep").toInt() > 1790);
        QCOMPARE(board.value("volume").toInt(-1), 0);
        const auto after = board.value("position").toInteger();
        QVERIFY(after >= before - 100 && after - before < 2200);
        QTest::qWait(710);
        board = call("status");
        const auto back = board.value("position").toInteger();
        QVERIFY(back > after + 500);
        QVERIFY(chat.sendMessage("把灵犀音箱的音乐转回电脑", &why));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 8000);
        auto pc = call("status");
        const auto answerText = chat.history().last().toObject().value("reply").toString();
        QVERIFY2(pc.value("mode") == "pc" && player.isPlaybackRequested(), qPrintable(answerText));
        QTRY_VERIFY_WITH_TIMEOUT(player.snapshot().status == PlaybackStatus::Playing &&
                                     player.snapshot().positionMs >= back - 120,
                                 5500);
        QVERIFY(player.snapshot().positionMs - back < 2500);
        QCOMPARE(player.snapshot().currentItem.url, song.getMusicUrl());
        QCOMPARE(pc.value("sleep").toInt(-1), 0);
        QCOMPARE(pc.value("underruns").toInt(-1), 0);
        QCOMPARE(pc.value("lost").toInt(-1), 0);
        qInfo() << "VLC -> board -> VLC positions (ms)" << before << after << back
                << player.snapshot().positionMs << "meter" << meter.value("peak").toInt();
        QVERIFY(network.requests.isEmpty());
    }
};
QTEST_MAIN(BoardPlaybackTest)
#include "tst_boardplayback.moc"
