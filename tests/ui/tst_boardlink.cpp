#include "interface/IPhonePlayback.h"
#include "interface/IPluginWidget.h"
#include "interface/IPluginMusicTools.h"
#include "music_assistant/directpluginplan.h"
#include "plugins/board_link/cardexport.h"
#include "plugins/board_link/boardaliases.h"
#include "tests/music_assistant/assistantfixtures.h"
#include "tests/plugin_runtime/commandcapabilityhost.h"
#include <QAudioFormat>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QPluginLoader>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>
#include <QWidget>
#include <QtEndian>

namespace
{
const QString provider = QStringLiteral("qt_music.board_link");
const QString handoff =
    QStringLiteral("小汐，把电脑正在播放的音乐转到桌上的音箱，音量调到20，半小时后自动关闭");
AssistantModelConfig localOnly()
{
    auto c = config();
    c.keyReader = [] { return QString(); };
    c.turnTimeoutMs = 8000;
    return c;
}
QByteArray read(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
QString idFor(const QString& path)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(QUrl::fromLocalFile(path).toEncoded(), QCryptographicHash::Sha256)
            .toHex());
}
QString firstSong()
{
    return QDir(QString::fromUtf8(QTMUSIC_TEST_MUSICS))
        .filePath(QStringLiteral("2002年的第一场雪 - 刀郎.mp3"));
}
} // namespace

class FakeBoardTools final : public QObject, public IPluginMusicTools
{
    Q_OBJECT
    Q_INTERFACES(IPluginMusicTools)
  public:
    QByteArray rules;
    QList<QPair<QString, QJsonObject>> calls;
    QString failOn;
    QByteArray toolReadme() const override { return rules; }
    QJsonObject invokeTool(const QString& name, const QJsonObject& args, QString* error) override
    {
        calls.append({name, args});
        if (name == failOn)
        {
            *error = "BOARD_MISSING";
            return {};
        }
        return {{"message", name + " OK"}};
    }
};

class BoardLinkTest final : public QObject, public IPhonePlayback
{
    Q_OBJECT
    Q_INTERFACES(IPhonePlayback)
    QPluginLoader loader{QString::fromUtf8(QTMUSIC_BOARD_PLUGIN_PATH)};
    IPluginMusicTools* tools = nullptr;
    QString pcId;
    bool pcPlaying = false;
    int pos = 64000, takes = 0;
    QString sourcePath = firstSong();
    QString localAudioPath(const QString& id) override
    {
        return id == idFor(sourcePath) ? sourcePath : QString();
    }
    QJsonObject dispatch(const QJsonObject& r) override
    {
        const auto op = r.value("op").toString();
        if (op == "take")
        {
            if (r.value("id") != pcId)
                return {{"error", "changed"}};
            pcPlaying = false;
            ++takes;
        }
        if (op == "transfer")
        {
            pcId = r.value("id").toString();
            pos = r.value("value").toInt();
            pcPlaying = true;
        }
        return {{"id", pcId},           {"title", QStringLiteral("2002年的第一场雪")},
                {"playing", pcPlaying}, {"duration", 300000},
                {"position", pos},      {"volume", 22}};
    }
  private slots:
    void initTestCase()
    {
        tools = qobject_cast<IPluginMusicTools*>(loader.instance());
        QVERIFY2(tools, qPrintable(loader.errorString()));
        QVERIFY(tools->toolReadme().contains("qtmusic-tools"));
    }
    void catalog()
    {
        CommandCapabilityHost host;
        const auto n = host.runtime.commandCatalog().size();
        host.runtime.setPluginTools(provider, loader.instance());
        const auto catalog = host.runtime.commandCatalog();
        QCOMPARE(catalog.size(), n + 14);
        QVERIFY(DirectPluginPlan::available(catalog));
        const auto match = [&](const QString& s) { return DirectPluginPlan::match(s, catalog); };
        const auto plan = match(handoff);
        QCOMPARE(plan.size(), 3);
        QCOMPARE(plan[0].toObject().value("name").toString(), "plugin.board.handoff");
        QCOMPARE(plan[0].toObject().value("args").toObject().value("target").toString(), "board");
        QCOMPARE(plan[1].toObject().value("args").toObject().value("level").toInt(), 20);
        QCOMPARE(plan[2].toObject().value("args").toObject().value("minutes").toInt(), 30);
        const QMap<QString, QString> cases{{"灵犀音箱状态", "status"},
                                           {"音箱里有哪些歌", "library"},
                                           {"灵犀音箱下一首", "transport"},
                                           {"用音箱播放《笨小孩》", "song"},
                                           {"音箱放时间你慢些走", "song"},
                                           {"请把板子的音量调到二十五", "volume"},
                                           {"小汐，音箱半小时后关掉", "sleep"},
                                           {"关闭音箱的灯光", "light"},
                                           {"把灵犀音箱的音乐转回电脑", "handoff"},
                                           {"灵犀音箱切到电脑遥控", "mode"},
                                           {"音箱切到tf卡", "source"},
                                           {"让灵犀音箱接着播", "handoff"},
                                           {"板子播放第十首", "track"},
                                           {"音箱播放第二张歌单", "list"},
                                           {"音箱单曲循环", "repeat"},
                                           {"音箱跳到第九十秒", "seek"}};
        for (auto i = cases.begin(); i != cases.end(); ++i)
        {
            const auto a = match(i.key());
            QVERIFY2(a.size() == 1, qPrintable(i.key()));
            QCOMPARE(a.first().toObject().value("name").toString(), "plugin.board." + i.value());
        }
        for (auto bad :
             {"别让灵犀音箱播放", "灵犀音箱不要下一首", "音箱音量101", "切歌", "灵犀音箱音量20，音量90",
              "如果音箱播放", "灵犀音箱播放第0首", "音箱音量调到40，删除本地音乐", "音箱切到电脑遥控吗？",
              "音箱播放，@静音", "电脑音量调到80", "音箱播放，电脑暂停", "音箱\n播放"})
            QVERIFY2(match(QString::fromUtf8(bad)).isEmpty(), bad);
        QString error;
        QVERIFY(tools->invokeTool("plugin.board.status", {}, &error).isEmpty());
        QCOMPARE(error, "PLUGIN_TOOL_UNAVAILABLE");
        host.runtime.setPluginTools(provider, nullptr);
        QVERIFY(!DirectPluginPlan::available(host.runtime.commandCatalog()));
        QVERIFY(!read(host.runtime.catalogReadmePath()).contains("plugin.board."));
    }
    void assistant()
    {
        FakeBoardTools board;
        board.rules = tools->toolReadme();
        FakeNetwork net;
        FakeExecutor music;
        CommandCapabilityHost host;
        host.runtime.setExecutor(&music);
        host.runtime.setPluginTools(provider, &board);
        AssistantChatRuntime chat(
            &host.runtime, ":memory:", true, [&] { return music.revision; }, nullptr, localOnly(), &net);
        QVERIFY(chat.chatState().value("localTools").toBool());
        QString error;
        QVERIFY2(chat.sendMessage(handoff, &error), qPrintable(error));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(board.calls.size(), 3);
        QCOMPARE(board.calls.at(0).first, "plugin.board.handoff");
        QCOMPARE(board.calls.at(1).second.value("level").toInt(), 20);
        QCOMPARE(board.calls.at(2).second.value("minutes").toInt(), 30);
        QVERIFY(chat.history().last().toObject().value("reply").toString().contains("sleep OK"));
        QVERIFY(!chat.sendMessage("音箱不要播放", &error));
        board.failOn = "plugin.board.handoff";
        QVERIFY(chat.sendMessage(handoff, &error));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(board.calls.size(), 4);
        QVERIFY(!chat.history().last().toObject().value("reply").toString().contains("sleep OK"));
        // A plugin disabled and then reloaded must not inherit the old request.
        QVERIFY(chat.sendMessage("音箱音量20", &error));
        host.runtime.setPluginTools(provider, nullptr);
        host.runtime.setPluginTools(provider, &board);
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(board.calls.size(), 4);
        host.runtime.setPluginTools(provider, nullptr);
        QVERIFY(!chat.sendMessage(handoff, &error));
        QVERIFY(net.requests.isEmpty());
        QVERIFY(music.executed.isEmpty());
    }
    void copiedTrack()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const QString original = QString(64, 'a');
        sourcePath = folder.filePath(QStringLiteral("同名曲目.mp3"));
        auto restore = qScopeGuard([&] { sourcePath = firstSong(); });
        QFile f(sourcePath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("song1");
        f.close();
        const auto id = idFor(sourcePath);
        const auto digest = QCryptographicHash::hash("song1", QCryptographicHash::Sha256).toHex();
        const QJsonObject aliases{
            {original, QJsonObject{{"local", id}, {"bytes", 5}, {"sha256", QString::fromLatin1(digest)}}}};
        QCOMPARE(BoardAliases::match(aliases, this, id, true), original);
        QCOMPARE(BoardAliases::match(aliases, this, original, false), id);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("song2");
        f.close();
        QVERIFY(BoardAliases::match(aliases, this, id, true).isEmpty());
        QVERIFY(BoardAliases::match(aliases, this, original, false).isEmpty());
    }
    void exportPlaylist()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        CardExport job;
        QSignalSpy done(&job, &CardExport::done);
        QString in = firstSong();
        if (!QFile::exists(in))
        {
            // A short 16 kHz mono fixture for clean checkouts with no private library.
            in = dir.filePath("test.wav");
            QFile f(in);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QByteArray::fromHex("52494646247d000057415645666d74201000000001000100803e0000007d000002"
                                        "00100064617461007d0000"));
            f.write(QByteArray(32000, 0));
            f.close();
        }
        const auto url = QUrl::fromLocalFile(in);
        QFile lrc(dir.filePath("test.lrc"));
        QVERIFY(lrc.open(QIODevice::WriteOnly));
        lrc.write(QStringLiteral("[00:00.000]风吹过湖面\n").toUtf8());
        lrc.close();
        const CardExport::Entry ok{url, QStringLiteral("月夜"), lrc.fileName()};
        const CardExport::Entry missing{QUrl::fromLocalFile(dir.filePath("absent.mp3")), {}, {}};
        job.start(dir.path(), "夜曲", {missing});
        QCOMPARE(done.size(), 1);
        QVERIFY(!done.takeFirst()[0].toBool());
        QVERIFY(!job.busy());
        job.start(dir.path(), "夜曲", {ok});
        job.cancel();
        QVERIFY(!job.busy());
        job.start(dir.path(), "夜曲", {ok});
        QVERIFY(!done.isEmpty() || done.wait(35000));
        QVERIFY2(done.first().at(0).toBool(), qPrintable(done.first().at(1).toString()));
        QDir out(done.first().at(1).toString());
        QCOMPARE(read(out.filePath("NAME.TXT")), QStringLiteral("夜曲").toUtf8());
        QCOMPARE(read(out.filePath("0001.LRC")), read(lrc.fileName()));
        QCOMPARE(read(out.filePath("INDEX.TXT")), QString("0001.WAV\t%1\t月夜\n").arg(idFor(in)).toUtf8());
        const auto font = read(out.filePath("FONT.BIN"));
        QVERIFY(font.size() >= 7 * 34 && font.size() % 34 == 0);
        auto wav = read(out.filePath("0001.WAV"));
        QVERIFY(wav.size() > 60000);
        QCOMPARE(wav.first(4), "RIFF");
        QCOMPARE(qFromLittleEndian<quint32>(wav.constData() + 24), quint32(32000));
        QCOMPARE(qFromLittleEndian<quint16>(wav.constData() + 22), quint16(1));
        QCOMPARE(qFromLittleEndian<quint32>(wav.constData() + 40), quint32(wav.size() - 44));
        // Explicitly requested only for the host-side FAT32 compatibility test.
        const auto fixture = qEnvironmentVariable("QTMUSIC_LINGXI_EXPORT_TEST");
        if (!fixture.isEmpty())
        {
            QVERIFY(!QFileInfo::exists(fixture));
            QVERIFY(QDir().mkpath(fixture));
            for (const auto& filename : out.entryList(QDir::Files))
                QVERIFY(QFile::copy(out.filePath(filename), QDir(fixture).filePath(filename)));
        }
        QCOMPARE(QDir(dir.filePath("QTMUSIC"))
                     .entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)
                     .size(),
                 1);
    }
    void hardware()
    {
        if (!qEnvironmentVariableIsSet("QTMUSIC_LINGXI_TEST"))
            QSKIP("Requires the provisioned Lingxi board");
        QVERIFY(QFile::exists(firstSong()));
        FakeNetwork net;
        FakeExecutor music;
        CommandCapabilityHost host;
        host.extraCapabilities.insert(PluginCapabilities::PhonePlayback, this);
        auto p = qobject_cast<IBasePlugin*>(loader.instance());
        QVERIFY(p);
        p->setCore(&host);
        auto call = [&](const QString& op, const QJsonObject& args = QJsonObject()) {
            QString err;
            auto r = tools->invokeTool("plugin.board." + op, args, &err);
            if (!err.isEmpty())
                r.insert("failure", err);
            return r;
        };
        auto tidy = qScopeGuard([&] {
            host.runtime.setPluginTools(provider, nullptr);
            call("sleep", {{"minutes", 0}});
            call("transport", {{"action", "pause"}});
            call("volume", {{"level", 20}});
            call("light", {{"style", "music"}});
            p->stopPlugin();
            p->cleanup();
            p->setCore(nullptr);
        });
        pcId = QString(64, 'b');
        pcPlaying = true;
        takes = 0;
        QVERIFY(p->initialize());
        QVERIFY(p->startPlugin());
        host.runtime.setExecutor(&music);
        host.runtime.setPluginTools(provider, loader.instance());
        AssistantChatRuntime chat(
            &host.runtime, ":memory:", true, [&] { return music.revision; }, nullptr, localOnly(), &net);
        QTRY_VERIFY_WITH_TIMEOUT(call("status").value("ok").toBool(), 8500);
        QTRY_COMPARE_WITH_TIMEOUT(call("library").value("items").toArray().size(), 3, 5500);
        QCOMPARE(call("status").value("mode").toString(), "pc");
        QVERIFY(chat.sendMessage(handoff));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(takes, 0);
        QVERIFY(pcPlaying);
        QCOMPARE(call("status").value("sleep").toInt(), 0);
        if (qEnvironmentVariableIsSet("QTMUSIC_LINGXI_COPY"))
        {
            sourcePath =
                QCoreApplication::applicationDirPath() + "/musics/" + QFileInfo(firstSong()).fileName();
            QVERIFY(QFile::exists(sourcePath));
        }
        pcId = idFor(sourcePath);
        QVERIFY(chat.sendMessage(handoff));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        const auto reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY2(takes == 1, qPrintable(reply));
        QVERIFY(!pcPlaying);
        auto s = call("status");
        QCOMPARE(s.value("mode").toString(), "local");
        QCOMPARE(s.value("track").toInt(), 1);
        QCOMPARE(s.value("volume").toInt(), 20);
        QVERIFY(s.value("position").toInt() >= 63500 && s.value("position").toInt() <= 68500);
        QVERIFY2(s.value("sleep").toInt() > 1790, qPrintable(reply));
        QVERIFY(!s.contains("id") && !s.contains("lyric"));
        QCOMPARE(call("light", {{"style", "warm"}}).value("led").toInt(), 2);
        QCOMPARE(call("light", {{"style", "music"}}).value("led").toInt(), 1);
        QCOMPARE(call("sleep", {{"minutes", 0}}).value("sleep").toInt(), 0);
        const auto path = qEnvironmentVariable("QTMUSIC_BOARD_SHOT");
        if (!path.isEmpty())
        {
            auto* widget = qobject_cast<IPluginWidget*>(loader.instance())->widget();
            QVERIFY(widget);
            widget->setAttribute(Qt::WA_DontShowOnScreen);
            widget->resize(850, 670);
            widget->show();
            QTest::qWait(340);
            QVERIFY(widget->grab().save(path));
            widget->hide();
        }
        const auto reverse = call("handoff", {{"target", "pc"}});
        QCOMPARE(reverse.value("mode").toString(), "pc");
        QVERIFY(pcPlaying);
        QVERIFY(pos >= 63500);
        QCOMPARE(call("mode", {{"target", "board"}}).value("mode").toString(), "local");
        QCOMPARE(call("transport", {{"action", "pause"}}).value("playing").toInt(), 0);
        QCOMPARE(call("volume", {{"level", 0}}).value("localVolume").toInt(-1), 0);
        QVERIFY(chat.sendMessage("音箱放时间你慢些走"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(call("status").value("track").toInt(), 3);
        QCOMPARE(call("song", {{"title", "这首歌并不存在"}}).value("failure").toString(),
                 "BOARD_SONG_MISSING");
        QCOMPARE(call("status").value("track").toInt(), 3);
        QVERIFY(chat.sendMessage("用音箱播放《笨小孩》"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(call("status").value("track").toInt(), 2);
        QCOMPARE(call("song", {{"title", "2002年的第一场雪"}}).value("track").toInt(), 1);
        QCOMPARE(call("transport", {{"action", "pause"}}).value("playing").toInt(), 0);
        QCOMPARE(call("volume", {{"level", 20}}).value("localVolume").toInt(), 20);
        QVERIFY(net.requests.isEmpty());
        QVERIFY(music.executed.isEmpty());
        QVERIFY(p->stopPlugin());
        QCOMPARE(call("status").value("failure").toString(), "PLUGIN_TOOL_UNAVAILABLE");
    }
};
QTEST_MAIN(BoardLinkTest)
#include "tst_boardlink.moc"
