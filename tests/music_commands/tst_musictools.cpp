#include "library_core/librarycore.h"
#include "library_core/libraryusersyncstore.h"
#include "library_core/musicplaylistcommands.h"
#include "music_assistant/assistantchatruntime.h"
#include "music_commands/musiccommandparser.h"
#include "music_commands/musiccommandcatalog.h"
#include "music_commands/musiccommandruntime.h"
#include "music_commands/musictoolservice.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrlQuery>

class Reply : public QNetworkReply
{
  public:
    QByteArray body;
    qint64 cursor = 0;
    bool aborted = false;
    Reply(QNetworkRequest request, QByteArray bytes, int status, QObject *parent)
        : QNetworkReply(parent), body(std::move(bytes))
    {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        open(ReadOnly | Unbuffered);
    }
    void deliver()
    {
        setFinished(true);
        emit readyRead();
        emit finished();
    }
    void abort() override
    {
        aborted = true;
        setError(OperationCanceledError, "cancelled");
        setFinished(true);
        emit finished();
    }
    qint64 bytesAvailable() const override
    {
        return body.size() - cursor + QIODevice::bytesAvailable();
    }
    qint64 readData(char *data, qint64 max) override
    {
        const qint64 count = qMin(max, qint64(body.size()) - cursor);
        if (count <= 0)
            return -1;
        memcpy(data, body.constData() + cursor, size_t(count));
        cursor += count;
        return count;
    }
};
class Network : public QNetworkAccessManager
{
  public:
    QJsonArray rows;
    std::function<QJsonArray(const QUrl &)> responder;
    QList<QUrl> requests;
    int status = 200, calls = 0;
    bool defer = false;
    QNetworkRequest last;
    QPointer<Reply> reply;
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        ++calls;
        last = request;
        requests.append(request.url());
        const auto responseRows = responder ? responder(request.url()) : rows;
        reply = new Reply(
            request,
            QJsonDocument(QJsonObject{{"payload", QJsonObject{{"list", responseRows}}}}).toJson(),
            status, this);
        if (!defer)
            QTimer::singleShot(0, reply, [target = reply] {
                if (target)
                    target->deliver();
            });
        return reply;
    }
};
struct Fixture
{
    QTemporaryDir directory;
    LibraryCore library;
    PlaybackSnapshot playback;
    MusicToolIdentity identity;
    Network network;
    MusicToolContext context;
    std::unique_ptr<MusicToolService> tools;
    std::unique_ptr<MusicCommandRuntime> runtime;
    struct Watch
    {
        QPointer<QObject> owner;
        std::function<void()> callback;
    };
    QList<Watch> watchers;
    int controls = 0;
    bool immediate = false;
    std::unique_ptr<AssistantChatRuntime> offlineChat()
    {
        AssistantModelConfig config;
        config.keyReader = [] { return QString(); };
        return std::make_unique<AssistantChatRuntime>(runtime.get(), directory.filePath("chat.db"),
            true, [this] { return qint64(playback.controlRevision); }, nullptr, config, &network);
    }
    Fixture(QString artist = QStringLiteral("Artist"), QString title = QStringLiteral("Night Jazz"))
    {
        const QString root = directory.path() + "/music";
        QDir().mkpath(root);
        QFile song(root + "/night.wav");
        song.open(QIODevice::WriteOnly);
        song.write("test");
        song.close();
        LibraryOpenOptions options;
        options.databasePath = directory.path() + "/library.db";
        options.roots = {{"music", root, LibraryRootKind::Reference, true}};
        options.metadataReader = [artist, title](const QUrl &) {
            return LibraryMediaMetadata{title, artist, "Album", 10000};
        };
        library.open(options);
        library.reconcileRoot("music");
        context.library = &library;
        context.identity = [this] { return identity; };
        context.playback = [this] { return playback; };
        context.control = [this](const QString &command, const QVector<PlaybackQueueItem> &queue) {
            ++controls;
            ++playback.controlRevision;
            if (command == "play")
            {
                ++playback.sessionId;
                playback.currentItem = queue.first();
                playback.hasCurrent = true;
            }
            playback.status = immediate ? (command == "pause"  ? PlaybackStatus::Paused
                                           : command == "stop" ? PlaybackStatus::Stopped
                                                               : PlaybackStatus::Playing)
                                        : PlaybackStatus::Opening;
        };
        context.observePlayback = [this](QObject *owner, std::function<void()> callback) {
            watchers.append({owner, std::move(callback)});
        };
        rebuild();
    }
    void rebuild()
    {
        runtime.reset();
        tools.reset();
        tools = std::make_unique<MusicToolService>(context, nullptr, &network);
        runtime = std::make_unique<MusicCommandRuntime>([] { return QJsonObject{}; });
        runtime->setExecutor(tools.get());
    }
    void notify()
    {
        const auto copy = watchers;
        for (const auto &w : copy)
            if (w.owner)
                w.callback();
    }
    MusicCommandRequest request(QString id, QString command, QJsonObject args = {})
    {
        MusicCommandRequest r;
        r.requestId = id;
        r.turnId = "turn";
        r.command = command;
        r.arguments = args;
        return r;
    }
    MusicCommandEvent run(QObject *owner, QString id, QString command, QJsonObject args = {})
    {
        if (!runtime->submit(owner, request(id, command, args)))
            return {};
        for (int i = 0; i < 200; ++i)
        {
            QCoreApplication::processEvents();
            for (const auto &e : runtime->readFeedback(owner, 0).events)
                if (e.requestId == id && e.phase == "completed")
                    return e;
            QTest::qWait(1);
        }
        return {};
    }
    QString localRef(QObject *owner)
    {
        const auto rows = run(owner, "search", "search", {{"source", "local"}, {"query", "Night"}})
                              .data.value("tracks")
                              .toArray();
        return rows.isEmpty() ? QString() : rows.first().toObject().value("trackRef").toString();
    }
    void server()
    {
        identity.scope = "server/user";
        identity.accountId = "user";
        identity.baseUrl = QUrl("https://paired.test");
        identity.request = {"paired", QByteArray("private-token"), QByteArray(32, 'x')};
        tools->refreshIdentity();
    }
};
class MusicToolsTest : public QObject
{
    Q_OBJECT
  private slots:
    void everydayRequestsDoNotNeedPunctuation()
    {
        Fixture f("周杰伦", "晴天");
        f.immediate = true;
        auto chat = f.offlineChat();
        for (const auto &words : QStringList{"我想听周杰伦的晴天", "播放周杰伦的歌", "播放晴天",
                                             "来首周杰伦的晴天", "播放本地音乐", "来一首歌"}) {
            int before = f.controls;
            QVERIFY2(chat->sendMessage(words), qPrintable(words));
            QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
            QCOMPARE(f.controls, before + 1);
            QCOMPARE(f.playback.currentItem.title, QStringLiteral("晴天"));
        }
        QVERIFY(chat->sendMessage("创建一个晚风歌单再把这首加到歌单晚风"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        const auto lists = f.library.playlists();
        QCOMPARE(lists.size(), 1);
        QCOMPARE(f.library.playlistItems(lists.first().playlistId).size(), 1);
        QVERIFY(chat->sendMessage("播放歌单晚风并暂停再继续"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        QCOMPARE(f.controls, 9);
        QVERIFY(!chat->sendMessage("播放第二首"));
        QVERIFY(!chat->sendMessage("播放《晴天》？"));
        QVERIFY(!chat->sendMessage("听说你能播放晴天"));
        QVERIFY(!chat->sendMessage("如果播放晴天然后收藏会怎样"));
        QCOMPARE(f.controls, 9);
    }
    void spokenLibraryUsesRealReferencesAndKeepsTitlesIntact()
    {
        Fixture f("草东没有派对", "山海");
        f.immediate = true;
        auto chat = f.offlineChat();
        QVERIFY(chat->sendMessage("帮我播放本地歌曲《山海》"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        QCOMPARE(f.playback.currentItem.title, QStringLiteral("山海"));
        QCOMPARE(f.controls, 1);
        QVERIFY(chat->sendMessage("创建一个叫「晚风」的歌单"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        QVERIFY(chat->sendMessage("把《山海》加入歌单「晚风」，然后播放歌单「晚风」"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        const auto reply = chat->history().last().toObject().value("reply").toString();
        QVERIFY2(reply.contains("山海") && reply.contains("加入"), qPrintable(reply));
        QCOMPARE(f.controls, 2);
        QVERIFY(chat->sendMessage("播放《不存在》，然后下一首"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        QCOMPARE(f.controls, 2);
        QVERIFY(chat->sendMessage("新建歌单《先暂停，然后下一首》"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        QCOMPARE(f.controls, 2);
        const auto lists = f.library.playlists();
        QVERIFY(std::any_of(lists.begin(), lists.end(), [](const auto &p) {
            return p.name == QStringLiteral("先暂停，然后下一首");
        }));
    }
    void spokenArtistCollectionIsAtomicAndExplicit()
    {
        Fixture f("周杰伦", "晴天");
        f.immediate = true;
        auto chat = f.offlineChat();
        QVERIFY(chat->sendMessage("创建一个周杰伦歌单，并把所有周杰伦的歌曲放进歌单，然后播放这个歌单"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        const auto reply = chat->history().last().toObject().value("reply").toString();
        QVERIFY2(reply.contains("1 首") && reply.contains("晴天"), qPrintable(reply));
        QCOMPARE(f.controls, 1);
        const auto count = f.library.playlists().size();
        QVERIFY(chat->sendMessage("创建一个周杰伦歌单并把所有周杰伦的歌曲放进歌单然后播放这个歌单"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        QCOMPARE(f.controls, 2);
        QCOMPARE(f.library.playlists().size(), count + 1);
        QVERIFY(chat->sendMessage("把本地歌手《无人》的所有歌做成歌单《空》"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        QCOMPARE(f.library.playlists().size(), count + 1);
        QCOMPARE(f.controls, 2);
    }
    void spokenResultsRequireAChoiceAndBelongToOneSession()
    {
        Fixture f("歌手甲", "山海");
        const auto root = f.directory.filePath("music");
        QFile other(root + "/other.wav");
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("different audio");
        other.close();
        f.library.reconcileRoot("music");
        f.immediate = true;
        auto chat = f.offlineChat();
        QVERIFY(chat->sendMessage("播放《山海》"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        const auto reply = chat->history().last().toObject().value("reply").toString();
        QVERIFY2(reply.contains("第几首") && reply.contains("2."), qPrintable(reply));
        QCOMPARE(f.controls, 0);
        auto *phone = qobject_cast<IHostAssistantChat *>(chat->createPrivateChat());
        QVERIFY(phone && !phone->sendMessage("播放第二首"));
        QVERIFY(chat->sendMessage("播放第二首"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        QCOMPARE(f.controls, 1);
        QVERIFY(!chat->sendMessage("播放第二首"));
        QVERIFY(chat->sendMessage("搜索本地歌曲《山海》"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1500);
        chat->invalidateContext();
        QVERIFY(!chat->sendMessage("选第一首"));
        QCOMPARE(f.controls, 1);
    }
    void ambiguousPlaylistNeedsAChoiceInTheSameConversation()
    {
        Fixture f("周杰伦", "晴天");
        auto chat = f.offlineChat();
        auto other = f.offlineChat();
        const auto ask = [&] {
            QVERIFY(chat->sendMessage("帮我创建一个周杰伦歌单"));
            QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1300);
            const auto reply = chat->history().last().toObject().value("reply").toString();
            QVERIFY2(reply.contains("空歌单") && reply.contains("按歌手收集"), qPrintable(reply));
            QVERIFY(f.library.playlists().isEmpty());
        };
        ask();
        QVERIFY(!other->sendMessage("按歌手收集"));
        QVERIFY(chat->sendMessage("算了"));
        QTRY_VERIFY(!chat->chatState().value("busy").toBool());
        QVERIFY(!chat->sendMessage("按歌手收集"));
        ask();
        chat->invalidateContext();
        QVERIFY(!chat->sendMessage("空歌单"));
        ask();
        QVERIFY(chat->sendMessage("把他的歌都放进去"));
        QTRY_VERIFY(!chat->chatState().value("busy").toBool());
        auto lists = f.library.playlists();
        QCOMPARE(lists.size(),1);
        QCOMPARE(lists.first().name, QStringLiteral("周杰伦"));
        QCOMPARE(f.library.playlistItems(lists.first().playlistId).size(),1);
        QVERIFY(!chat->sendMessage("按歌手收集"));
        QVERIFY(chat->sendMessage("建一个晚风歌单"));
        QTRY_VERIFY(!chat->chatState().value("busy").toBool());
        QVERIFY(chat->sendMessage("只建空歌单"));
        QTRY_VERIFY(!chat->chatState().value("busy").toBool());
        lists = f.library.playlists();
        QCOMPARE(lists.size(),2);
        for (const auto &list : lists)
            if (list.name == "晚风") QCOMPARE(f.library.playlistItems(list.playlistId).size(),0);
        QCOMPARE(f.controls,0);
    }
    void spokenTrackDetailsAndPlaylistPositionUseReturnedReferences()
    {
        Fixture f("Test Singer","山海");
        f.immediate = true;
        auto chat = f.offlineChat();
        QVERIFY(chat->sendMessage("查看《山海》的歌曲详情"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1200);
        const auto details = chat->history().last().toObject().value("reply").toString();
        QVERIFY2(details.contains("山海") && details.contains("Test Singer"),qPrintable(details));
        QVERIFY(!details.contains("trk_"));
        QCOMPARE(f.controls, 0);
        QVERIFY(chat->sendMessage("创建歌单《晚风》，把《山海》加入歌单《晚风》"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1200);
        QVERIFY(chat->sendMessage("播放歌单《晚风》的第二首"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1200);
        QCOMPARE(f.controls, 0);
        QVERIFY(chat->sendMessage("播放歌单《晚风》的第一首"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1200);
        QCOMPARE(f.controls, 1);
        QCOMPARE(f.playback.currentItem.title, QStringLiteral("山海"));
    }
    void spokenSeekingUsesTheCurrentRecording()
    {
        Fixture f;
        f.playback.hasCurrent = true;
        f.playback.status = PlaybackStatus::Playing;
        f.playback.durationMs = 200000;
        f.playback.positionMs = 20000;
        f.context.configurePlayback = [&](const QString &name, const QJsonObject &args) {
            QCOMPARE(name, "seek");
            ++f.playback.controlRevision;
            f.playback.positionMs = args.value("positionMs").toInteger();
        };
        f.rebuild();
        auto chat = f.offlineChat();
        for (const auto &[words, ms] : QList<QPair<QString,int>>{
                 {"快进半分钟", 50000}, {"往回退十秒", 40000}, {"跳到一分半", 90000},
                 {"跳到 02:05", 125000}, {"进度调到百分之六十", 120000},
                 {"从头播放", 0}, {"快进五秒，再快进五秒", 10000}}) {
            QVERIFY2(chat->sendMessage(words), qPrintable(words));
            QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
            QCOMPARE(f.playback.positionMs, ms);
        }
        QVERIFY(!chat->sendMessage("跳到 02:78"));
        QObject owner;
        QCOMPARE(f.run(&owner, "tooFar", "seek", {{"seconds", 201}}).code, "SEEK_OUT_OF_RANGE");
        QCOMPARE(f.run(&owner, "conflict", "seek", {{"seconds", 1}, {"percent", 10}}).code, "INVALID_ARGUMENTS");
        f.playback.durationMs = 0;
        QCOMPARE(f.run(&owner, "stream", "seek", {{"percent", 50}}).code, "SEEK_UNAVAILABLE");
        QCOMPARE(f.playback.positionMs, 10000);
    }
    void spokenQueuePlaybackAndFavoritesStayOnTheRightTrack()
    {
        Fixture f;
        PlaybackQueueSnapshot queue;
        for (const auto &title : QStringList{"山海", "晴天"}) {
            PlaybackQueueItem song;
            song.title = song.musicId = title;
            song.url = QUrl("https://user:private@paired.test/media");
            queue.items.append(song);
        }
        f.context.queue = [&] { return queue; };
        f.context.playIndex = [&](int index) {
            ++f.playback.controlRevision;
            ++f.playback.sessionId;
            f.playback.hasCurrent = true;
            f.playback.currentItem = queue.items.at(index);
            f.playback.currentIndex = index;
            f.playback.status = PlaybackStatus::Playing;
        };
        QStringList saved;
        f.context.favorite = [&](const PlaybackQueueItem &item, bool liked) {
            if (liked) saved.append(item.musicId);
            else saved.removeAll(item.musicId);
            return true;
        };
        f.rebuild();
        auto chat = f.offlineChat();
        QVERIFY(chat->sendMessage("看看播放队列"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
        const auto reply = chat->history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains("山海") && reply.contains("晴天"));
        QObject owner;
        QVERIFY(!QJsonDocument(f.run(&owner, "queue", "queue.list").data).toJson().contains("private"));
        QVERIFY(chat->sendMessage("播放队列里的第二首，然后把这首收藏起来"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
        QCOMPARE(saved, QStringList{"晴天"});
        QVERIFY(chat->sendMessage("取消收藏这首歌"));
        ++f.playback.controlRevision;
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
        QCOMPARE(saved, QStringList{"晴天"});
        QVERIFY(chat->sendMessage("播放队列第六首，再取消收藏"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
        QCOMPARE(saved, QStringList{"晴天"});
        QVERIFY(chat->sendMessage("取消收藏"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
        QVERIFY(saved.isEmpty());
    }
    void spokenControlsUseReceiptsAcrossSteps()
    {
        Fixture f;
        QStringList calls;
        f.context.configurePlayback = [&](const QString &command, const QJsonObject &args) {
            calls.append(command);
            ++f.playback.controlRevision;
            if (command == "volume.set") f.playback.volume = args.value("value").toInt();
            if (command == "mode.set") f.playback.mode = PlaybackMode::RepeatOne;
        };
        f.rebuild();
        auto chat = f.offlineChat();
        QString error;
        QVERIFY2(chat->sendMessage("小汐，先把音量调到三十，再开单曲循环。", &error), qPrintable(error));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
        QCOMPARE(calls, QStringList({"volume.set", "mode.set"}));
        QCOMPARE(f.playback.volume, 30);
        QCOMPARE(f.playback.mode, PlaybackMode::RepeatOne);
        const auto reply = chat->history().last().toObject().value("reply").toString();
        QVERIFY2(reply.contains("30") && reply.contains("单曲循环"), qPrintable(reply));
        QVERIFY(chat->sendMessage("声音小一点"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
        QCOMPARE(f.playback.volume, 25);
        for (const auto &input : QStringList{"不要静音", "如果切到下一首会怎样", "先暂停，然后随便做点什么",
                                            "音量调到110", "《暂停》", "下一首是什么意思", "能不能别开单曲循环"})
            QVERIFY2(!chat->sendMessage(input), qPrintable(input));
        QCOMPARE(calls.size(), 3);
        QCOMPARE(f.controls, 0);
    }
    void spokenFailureStopsRemainingWrites()
    {
        Fixture f;
        auto chat = f.offlineChat();
        QVERIFY(chat->sendMessage("先暂停，然后打开设置"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1000);
        const auto reply = chat->history().last().toObject().value("reply").toString();
        QCOMPARE(reply, musicCommandErrorText("NO_CURRENT_TRACK"));
        QCOMPARE(f.controls, 0);
    }
    void configurationWaitsForActualStateAndRejectsStaleRequests()
    {
        Fixture f;
        QObject owner;
        int changes = 0;
        f.context.configurePlayback = [&](const QString&, const QJsonObject&) { ++changes; };
        f.context.timeoutMs = 25;
        f.rebuild();
        QVERIFY(f.runtime->submit(&owner, f.request("volume", "volume.set", {{"value", 42}})));
        QCoreApplication::processEvents();
        QCOMPARE(changes, 1);
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().phase, "accepted");
        f.playback.volume = 42;
        f.notify();
        auto result = f.runtime->readFeedback(&owner, 0).events.last();
        QCOMPARE(result.outcome, "succeeded");
        QCOMPARE(result.data.value("volume").toInt(), 42);
        QVERIFY(!f.playback.hasCurrent); // Audio preferences work before loading a track.
        auto stale = f.request("stale-volume", "volume.set", {{"value", 50}});
        stale.expectedControlRevision = 999;
        QVERIFY(f.runtime->submit(&owner, stale));
        QCoreApplication::processEvents();
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().code, "STALE_CONTEXT");
        QCOMPARE(changes, 1);
        const auto timeout = f.run(&owner, "unconfirmed-volume", "volume.set", {{"value", 51}});
        QCOMPARE(timeout.outcome, "timed_out");
        QCOMPARE(timeout.data.value("volume").toInt(), 42);
    }
    void configurationReportsMuteModeAndSupersession()
    {
        Fixture f;
        QObject owner;
        f.context.configurePlayback = [&](const QString& command, const QJsonObject& args) {
            if (command == "mute.set") f.playback.muted = args.value("muted").toBool();
            if (command == "mode.set") f.playback.mode = PlaybackMode::RepeatOne;
        };
        f.rebuild();
        const auto muted = f.run(&owner, "mute", "mute.set", {{"muted", true}});
        QCOMPARE(muted.outcome, "succeeded");
        QVERIFY(muted.data.value("muted").toBool());
        const auto mode = f.run(&owner, "mode", "mode.set", {{"mode", "repeat-one"}});
        QCOMPARE(mode.outcome, "succeeded");
        QCOMPARE(mode.data.value("mode").toString(), "repeat-one");
        QVERIFY(f.runtime->submit(&owner, f.request("volume", "volume.set", {{"value", 55}})));
        QCoreApplication::processEvents();
        ++f.playback.controlRevision;
        f.notify();
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().code, "SUPERSEDED");
    }
    void adjacentTrackCommandsWaitForPlayback()
    {
        Fixture f;
        QObject owner;
        QCOMPARE(f.run(&owner, "empty-next", "next").code, "NO_CURRENT_TRACK");
        QCOMPARE(f.controls, 0);
        f.playback.hasCurrent = true;
        f.playback.queueSize = 2;
        QVERIFY(f.runtime->submit(&owner, f.request("next", "next")));
        QCoreApplication::processEvents();
        QCOMPARE(f.controls, 1);
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().phase, "accepted");
        f.playback.status = PlaybackStatus::Playing;
        f.notify();
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().code, "PLAYING");
        f.immediate = true;
        QCOMPARE(f.run(&owner, "previous", "previous").code, "PLAYING");
        QCOMPARE(f.controls, 2);
    }
    void pagesRequireActualOpeningAndServerStatusIsProjected()
    {
        Fixture f;
        QObject owner;
        QString opened;
        f.context.openPage = [&](const QString& page) { opened = page; return page == "settings"; };
        f.context.serverStatus = [] { return QJsonObject{{"enabled", true}, {"syncing", false},
            {"secret", "do-not-leak"}, {"servers", QJsonArray{QJsonObject{{"displayName", "Home"},
                {"state", "online"}, {"active", true}, {"trackCount", 17},
                {"token", "do-not-leak"}, {"address", "https://private-address"}}}}}; };
        f.rebuild();
        auto result = f.run(&owner, "open", "app.open", {{"page", "settings"}});
        QCOMPARE(result.code, "PAGE_OPENED");
        QCOMPARE(opened, "settings");
        QVERIFY(result.data.value("opened").toBool());
        QCOMPARE(f.run(&owner, "missing", "app.open", {{"page", "assistant"}}).code, "PAGE_UNAVAILABLE");
        result = f.run(&owner, "server", "server.status");
        QCOMPARE(result.outcome, "succeeded");
        QCOMPARE(result.data.value("servers").toArray().first().toObject().value("trackCount").toInt(), 17);
        const auto bytes = QJsonDocument(result.data).toJson();
        QVERIFY(!bytes.contains("do-not-leak"));
        QVERIFY(!bytes.contains("private-address"));
        QCOMPARE(f.controls, 0);
    }
    void albumCollectionCreatesAtomicallyAndBulkAdditionDeduplicates()
    {
        Fixture f;
        QObject owner, outsider;
        const auto root = f.directory.path() + "/music";
        for (int i = 0; i < 74; ++i)
        {
            QFile file(root + QString("/track%1.wav").arg(i));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QByteArray("test") + QByteArray::number(i));
        }
        QVERIFY(f.library.reconcileRoot("music").succeeded());
        const auto selected = f.run(
            &owner, "select", "tracks.select",
            {{"source", "local"}, {"kind", "album"}, {"query", "Album"}, {"artist", "Artist"}});
        QCOMPARE(selected.code, "OK");
        QCOMPARE(selected.data.value("count").toInt(), 75);
        QVERIFY(selected.data.value("complete").toBool());
        const auto ref = selected.data.value("selectionRef").toString();
        QCOMPARE(f.run(&owner, "repeat-select", "tracks.select",
                       {{"source", "local"}, {"kind", "album"}, {"query", "Album"}})
                     .data.value("selectionRef")
                     .toString(),
                 ref);
        QCOMPARE(f.run(&outsider, "foreign", "playlist.create",
                       {{"name", "Forbidden"}, {"selectionRef", ref}})
                     .code,
                 "UNKNOWN_REFERENCE");
        const auto created = f.run(&owner, "create", "playlist.create",
                                   {{"name", QStringLiteral("专辑精选")}, {"selectionRef", ref}});
        QCOMPARE(created.outcome, "succeeded");
        QCOMPARE(created.data.value("added").toInt(), 75);
        const auto playlists = f.library.playlists();
        QCOMPARE(playlists.size(), 1);
        QCOMPARE(playlists.first().name, QStringLiteral("专辑精选"));
        QCOMPARE(playlists.first().coverPath, ":/images/bg.png");
        QCOMPARE(f.library.playlistItems(playlists.first().playlistId).size(), 75);
        QVERIFY(
            f.library.updatePlaylistCover(playlists.first().playlistId, ":/images/ilikebg.png"));
        const auto added =
            f.run(&owner, "add", "playlist.addselection",
                  {{"playlistRef", created.data.value("playlistRef")}, {"selectionRef", ref}});
        QCOMPARE(added.data.value("skipped").toInt(), 75);
        QCOMPARE(added.data.value("added").toInt(), 0);
        QCOMPARE(f.library.playlistItems(playlists.first().playlistId).size(), 75);
        QCOMPARE(f.library.playlists().first().coverPath, ":/images/ilikebg.png");
        QCOMPARE(f.controls, 0);
        QCOMPARE(f.run(&owner, "wrong-field", "tracks.select",
                       {{"source", "local"}, {"kind", "artist"}, {"query", "Album"}})
                     .code,
                 "EMPTY_SELECTION");
        QCOMPARE(f.run(&owner, "missing", "tracks.select",
                       {{"source", "local"}, {"kind", "album"}, {"query", "Alb"}})
                     .code,
                 "EMPTY_SELECTION");
    }
    void serverArtistSelectionPaginatesAndFiltersExactFields()
    {
        Fixture f;
        QObject owner;
        f.server();
        f.network.responder = [](const QUrl &url) {
            const int offset = QUrlQuery(url).queryItemValue("offset").toInt();
            QJsonArray rows;
            for (int i = offset; i < qMin(offset + 51, 123); ++i)
                rows.append(QJsonObject{{"music_id", QString::number(i)},
                                        {"title", "Artist"},
                                        {"artist", i % 2 == 0 ? "Artist" : "Other"},
                                        {"album", "Album"}});
            return rows;
        };
        const auto selected =
            f.run(&owner, "select", "tracks.select",
                  {{"source", "server"}, {"kind", "artist"}, {"query", "Artist"}});
        QCOMPARE(selected.code, "OK");
        QCOMPARE(selected.data.value("count").toInt(), 62);
        QCOMPARE(f.network.calls, 3);
        QCOMPARE(QUrlQuery(f.network.requests[1]).queryItemValue("offset"), "50");
        QCOMPARE(QUrlQuery(f.network.requests[2]).queryItemValue("offset"), "100");
        const auto created =
            f.run(&owner, "unsynced", "playlist.create",
                  {{"name", "NotEmpty"}, {"selectionRef", selected.data.value("selectionRef")}});
        QCOMPARE(created.code, "CATALOG_NOT_SYNCED");
        QVERIFY(f.library.playlists().isEmpty());
        QCOMPARE(f.controls, 0);
    }
    void tagCollectionUsesRealReferenceAndSurvivesOverFiftyTracks()
    {
        Fixture f;
        QObject owner;
        f.server();
        RemoteCatalogSnapshot snapshot;
        snapshot.serverId = "paired";
        snapshot.displayName = "Test";
        snapshot.protocolVersion = 1;
        snapshot.revision = 1;
        for (int i = 0; i < 63; ++i)
        {
            RemoteCatalogEntry entry;
            entry.mediaId = QString::number(i);
            entry.versionTag = "1";
            entry.title = QString("Track %1").arg(i);
            entry.artist = "Artist";
            entry.album = "Album";
            entry.streamUrl = QUrl("https://paired.test/media/stream/" + entry.mediaId);
            snapshot.entries.append(entry);
        }
        QString error;
        QVERIFY2(f.library.applyRemoteSnapshot(snapshot, &error), qPrintable(error));
        f.network.responder = [](const QUrl &url) {
            if (url.path() == "/tags")
                return QJsonArray{QJsonObject{{"tag_key", "jazz"}, {"title", "Jazz"}}};
            QJsonArray rows;
            const int offset = QUrlQuery(url).queryItemValue("offset").toInt();
            for (int i = offset; i < qMin(offset + 51, 63); ++i)
                rows.append(QJsonObject{{"music_id", QString::number(i)},
                                        {"title", QString("Track %1").arg(i)},
                                        {"artist", "Artist"},
                                        {"album", "Album"}});
            return rows;
        };
        auto chat = f.offlineChat();
        QVERIFY(chat->sendMessage("查看音乐馆标签《Jazz》下的歌曲"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1600);
        const auto tracks = chat->history().last().toObject().value("reply").toString();
        QVERIFY2(tracks.contains("Track 0") && !tracks.contains("tag_"),qPrintable(tracks));
        QCOMPARE(f.network.last.url().path(), "/tags/jazz/music");
        QVERIFY(chat->sendMessage("把音乐馆标签《Jaz》的歌做成歌单《模糊》"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 1600);
        QVERIFY(f.library.playlists().isEmpty()); // A partial tag match never authorizes a bulk write.
        const auto tags = f.run(&owner, "tags", "tags.search", {{"query", "Jazz"}});
        const auto tagRef = tags.data.value("tags").toArray().first().toObject().value("tagRef");
        const auto selected = f.run(&owner, "select", "tracks.select",
                                    {{"source", "server"}, {"kind", "tag"}, {"tagRef", tagRef}});
        QCOMPARE(selected.code, "OK");
        QCOMPARE(selected.data.value("count").toInt(), 63);
        QCOMPARE(f.network.last.url().path(), "/tags/jazz/music");
        const auto created = f.run(
            &owner, "create", "playlist.create",
            {{"name", "Jazz collection"}, {"selectionRef", selected.data.value("selectionRef")}});
        QCOMPARE(created.code, "OK");
        QCOMPARE(created.data.value("added").toInt(), 63);
        QCOMPARE(f.library.playlistItems(f.library.playlists().first().playlistId).size(), 63);
        const auto pending = LibraryUserSyncStore(f.library.databasePath()).pending("user", 100);
        QCOMPARE(pending.size(), 64);
        bool foundCover = false;
        for (const auto &mutation : pending)
            if (mutation.entityType == "playlist")
                foundCover = mutation.payload.value("coverUrl") == ":/images/bg.png";
        QVERIFY(foundCover);
        QVERIFY(chat->sendMessage("把音乐馆标签《Jazz》的所有歌做成歌单《本周收藏》"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat->chatState().value("busy").toBool(), 2500);
        const auto confirmation = chat->history().last().toObject().value("reply").toString();
        QVERIFY2(confirmation.contains("本周收藏") && confirmation.contains("63"),qPrintable(confirmation));
        QCOMPARE(f.library.playlists().size(), 2);
        f.identity.scope = "other/user";
        f.tools->refreshIdentity();
        QCOMPARE(f.run(&owner, "expired", "playlist.create",
                       {{"name", "Expired"}, {"selectionRef", selected.data.value("selectionRef")}})
                     .code,
                 "UNKNOWN_REFERENCE");
    }
    void selectionLimitAndCancellationNeverWrite()
    {
        Fixture f;
        QObject owner;
        f.server();
        f.network.responder = [](const QUrl &url) {
            QJsonArray rows;
            int offset = QUrlQuery(url).queryItemValue("offset").toInt();
            for (int i = offset; i < offset + 51; ++i)
                rows.append(QJsonObject{{"music_id", QString::number(i)}, {"artist", "Artist"}});
            return rows;
        };
        QCOMPARE(f.run(&owner, "limit", "tracks.select",
                       {{"source", "server"}, {"kind", "artist"}, {"query", "Artist"}})
                     .code,
                 "SELECTION_TOO_LARGE");
        QVERIFY(f.library.playlists().isEmpty());
        f.network.defer = true;
        QVERIFY(f.runtime->submit(
            &owner, f.request("cancel", "tracks.select",
                              {{"source", "server"}, {"kind", "artist"}, {"query", "Artist"}})));
        QCoreApplication::processEvents();
        f.runtime->cancelOwner(&owner);
        QVERIFY(!f.network.reply || f.network.reply->aborted);
        QVERIFY(f.library.playlists().isEmpty());
    }
    void livePetPlaysDespiteUnverifiedHistory()
    {
        if (!qEnvironmentVariableIsSet("QTMUSIC_ASSISTANT_PLAYBACK_LIVE_TEST"))
            QSKIP("Opt-in real model with synthetic history and an isolated music library");
        Fixture f(QStringLiteral("草东没有派对"), QStringLiteral("山海"));
        f.immediate = true;
        const auto path = f.directory.filePath("chat.sqlite");
        {
            ChatHistoryStore history(path, true);
            QVERIFY(history.beginTurn("old", QStringLiteral("播放草东没有派对的山海")));
            QVERIFY(history.finishTurn("old", QStringLiteral("正在播放《山海》～"), "happy", true, "complete"));
        }
        AssistantChatRuntime chat(f.runtime.get(), path, true,
                                  [&] { return qint64(f.playback.controlRevision); });
        QVERIFY(chat.sendMessage(QStringLiteral("播放本地歌曲《山海》")));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 95000);
        QCOMPARE(f.controls, 1);
        QCOMPARE(f.playback.status, PlaybackStatus::Playing);
        QCOMPARE(f.playback.currentItem.title, QStringLiteral("山海"));
        QVERIFY2(chat.history().last().toObject().value("state") == "complete",
                 qPrintable(chat.history().last().toObject().value("reply").toString()));
    }
    void livePetUnderstandsCreateSynonym()
    {
        if (!qEnvironmentVariableIsSet("QTMUSIC_ASSISTANT_PLAYLIST_LIVE_TEST"))
            QSKIP("Opt-in real model, isolated temporary library");
        Fixture f(QStringLiteral("草东没有派对"));
        AssistantChatRuntime chat(f.runtime.get(), f.directory.filePath("chat.sqlite"), true,
                                  [&] { return qint64(f.playback.controlRevision); });
        QVERIFY(chat.sendMessage(QStringLiteral(
            "创造一个本地歌单，将本地草东没有派对的歌曲都放入该歌单")));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 95000);
        QVERIFY2(chat.history().last().toObject().value("state") == "complete",
                 qPrintable(chat.history().last().toObject().value("reply").toString()));
        QCOMPARE(f.library.playlists().size(), 1);
        const auto playlist = f.library.playlists().first();
        QVERIFY(!playlist.name.isEmpty());
        QCOMPARE(playlist.coverPath, ":/images/bg.png");
        QCOMPARE(f.library.playlistItems(playlist.playlistId).size(), 1);
        QCOMPARE(f.controls, 0);
    }
    void livePetCreatesArtistPlaylistAndAddsAlbum()
    {
        if (!qEnvironmentVariableIsSet("QTMUSIC_ASSISTANT_PLAYLIST_LIVE_TEST"))
            QSKIP("Opt-in real model, isolated temporary library");
        Fixture f;
        AssistantChatRuntime chat(f.runtime.get(), f.directory.filePath("chat.sqlite"), true,
                                  [&] { return qint64(f.playback.controlRevision); });
        QString error;
        QVERIFY2(chat.sendMessage(
                     QStringLiteral("请把本地歌手 Artist "
                                    "的全部歌曲创建成一个歌单，命名为《Artist精选》。不要播放。"),
                     &error),
                 qPrintable(error));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 95000);
        QCOMPARE(f.library.playlists().size(), 1);
        const auto playlist = f.library.playlists().first();
        QCOMPARE(playlist.name, QStringLiteral("Artist精选"));
        QCOMPARE(playlist.coverPath, ":/images/bg.png");
        QCOMPARE(f.library.playlistItems(playlist.playlistId).size(), 1);
        QCOMPARE(f.controls, 0);
        QVERIFY(chat.sendMessage(
            QStringLiteral("请把本地专辑 Album 的全部歌曲加入已有歌单《Artist精选》，不要播放。")));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 95000);
        QCOMPARE(f.library.playlists().size(), 1);
        QCOMPARE(f.library.playlistItems(playlist.playlistId).size(), 1);
        QVERIFY2(chat.history().last().toObject().value("state") == "complete",
                 qPrintable(chat.history().last().toObject().value("reply").toString()));
        QCOMPARE(f.controls, 0);
        bool selected = false, bulkAdded = false;
        for (const auto &event : f.runtime->readFeedback(&chat, 0, 100).events)
        {
            selected |= event.phase == "completed" && event.data.contains("selectionRef");
            bulkAdded |= event.phase == "completed" && event.data.value("skipped").toInt() == 1;
        }
        QVERIFY(selected);
        QVERIFY(bulkAdded);
        // The real model talks to a fake paired server backed by an actual temporary catalog.
        f.server();
        RemoteCatalogSnapshot snapshot;
        snapshot.serverId = "paired";
        snapshot.displayName = "Test";
        snapshot.protocolVersion = 1;
        snapshot.revision = 1;
        RemoteCatalogEntry entry;
        entry.mediaId = "jazz-song";
        entry.versionTag = "1";
        entry.title = "Jazz song";
        entry.artist = "Jazz artist";
        entry.album = "Jazz album";
        entry.streamUrl = QUrl("https://paired.test/media/stream/jazz-song");
        snapshot.entries = {entry};
        QVERIFY2(f.library.applyRemoteSnapshot(snapshot, &error), qPrintable(error));
        f.network.responder = [](const QUrl &url) {
            if (url.path() == "/tags")
                return QJsonArray{QJsonObject{{"tag_key", "jazz"}, {"title", "Jazz"}}};
            return QJsonArray{QJsonObject{{"music_id", "jazz-song"},
                                          {"title", "Jazz song"},
                                          {"artist", "Jazz artist"},
                                          {"album", "Jazz album"}}};
        };
        QVERIFY(chat.sendMessage(QStringLiteral(
            "请把音乐馆里带 Jazz 标签的所有歌曲创建成一个歌单，命名为《爵士时光》。不要播放。")));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 95000);
        QVERIFY2(chat.history().last().toObject().value("state") == "complete",
                 qPrintable(chat.history().last().toObject().value("reply").toString()));
        const auto lists = f.library.playlists();
        QCOMPARE(lists.size(), 2);
        bool createdJazz = false;
        for (const auto &list : lists)
            if (list.name == QStringLiteral("爵士时光"))
            {
                createdJazz = true;
                QCOMPARE(list.coverPath, ":/images/bg.png");
                QCOMPARE(f.library.playlistItems(list.playlistId).size(), 1);
            }
        QVERIFY(createdJazz);
        QCOMPARE(f.controls, 0);
    }
    void schemasRejectExtraAuthorityAndMalformedTypes()
    {
        MusicCommandRequest request;
        QString error;
        QVERIFY(parseCommandLine("/search {\"source\":\"server\",\"query\":\"爵士\"}", &request,
                                 &error));
        for (const auto &text :
             QStringList{"/search {\"source\":\"server\",\"query\":\"a\",\"url\":\"https://evil\"}",
                         "/play {}", "/play {\"trackRef\":\"a\",\"playlistRef\":\"b\"}",
                         "/playlist.add {\"playlistRef\":\"p\",\"trackRefs\":[]}",
                         "/tags.tracks {\"tagRef\":\"x\",\"match\":\"all\"}",
                         "/search {\"source\":\"local\",\"query\":\"x\",\"limit\":1.5}"})
            QVERIFY2(!parseCommandLine(text, &request, &error), qPrintable(text));
    }
    void localSearchReferencesAndPlaylistFlow()
    {
        Fixture f;
        QObject owner, outsider;
        QVERIFY(f.library.isReady());
        const auto ref = f.localRef(&owner);
        QVERIFY(ref.startsWith("trk_"));
        QCOMPARE(f.run(&outsider, "get", "track.get", {{"trackRef", ref}}).code,
                 "UNKNOWN_REFERENCE");
        auto detail = f.run(&owner, "get", "track.get", {{"trackRef", ref}});
        QCOMPARE(detail.data.value("title").toString(), "Night Jazz");
        QVERIFY(!QJsonDocument(detail.data).toJson().contains(f.directory.path().toUtf8()));
        const auto created = f.run(&owner, "create", "playlist.create", {{"name", "Evening"}});
        QCOMPARE(created.outcome, "succeeded");
        const QString playlist = created.data.value("playlistRef").toString();
        QVERIFY(!playlist.isEmpty());
        const auto added = f.run(&owner, "add", "playlist.add",
                                 {{"playlistRef", playlist}, {"trackRefs", QJsonArray{ref, ref}}});
        QCOMPARE(added.outcome, "succeeded");
        const auto items = added.data.value("items").toArray();
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].toObject().value("outcome").toString(), "added");
        QCOMPARE(items[1].toObject().value("outcome").toString(), "skipped");
        f.immediate = true;
        const auto played = f.run(&owner, "play", "play", {{"playlistRef", playlist}});
        QCOMPARE(played.code, "PLAYING");
        QCOMPARE(f.controls, 1);
    }
    void playbackWaitsForRealStateAndReportsSupersession()
    {
        Fixture f;
        QObject owner;
        const QString ref = f.localRef(&owner);
        QVERIFY(f.runtime->submit(&owner, f.request("play", "play", {{"trackRef", ref}})));
        QCoreApplication::processEvents();
        QCOMPARE(f.controls, 1);
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().phase, "accepted");
        f.playback.status = PlaybackStatus::Playing;
        f.notify();
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().code, "PLAYING");
        QVERIFY(f.runtime->submit(&owner, f.request("again", "play", {{"trackRef", ref}})));
        QCoreApplication::processEvents();
        ++f.playback.controlRevision;
        f.notify();
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().code, "SUPERSEDED");
        QVERIFY(f.runtime->submit(&owner, f.request("stale", "play", {{"trackRef", ref}})));
        ++f.playback.controlRevision;
        QCoreApplication::processEvents();
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().code, "STALE_CONTEXT");
        QCOMPARE(f.controls, 2);
    }
    void cancellationAndTimeoutDoNotStopSubmittedPlayback()
    {
        Fixture f;
        f.context.timeoutMs = 20;
        f.rebuild();
        QObject owner;
        const QString ref = f.localRef(&owner);
        QVERIFY(f.runtime->submit(&owner, f.request("play", "play", {{"trackRef", ref}})));
        QCoreApplication::processEvents();
        f.runtime->cancelOwner(&owner);
        auto event = f.runtime->readFeedback(&owner, 0).events.last();
        QCOMPARE(event.outcome, "cancelled");
        QVERIFY(event.data.value("submitted").toBool());
        QCOMPARE(f.controls, 1);
        const auto timeout = f.run(&owner, "timeout", "play", {{"trackRef", ref}});
        QCOMPARE(timeout.outcome, "timed_out");
        QVERIFY(timeout.data.value("submitted").toBool());
        const int size = f.runtime->readFeedback(&owner, 0).events.size();
        f.playback.status = PlaybackStatus::Playing;
        f.notify();
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.size(), size);
    }
    void serverSearchIsBoundedPairedAndCorrelated()
    {
        Fixture f;
        QObject owner;
        f.server();
        f.network.rows = QJsonArray{QJsonObject{{"music_id", "real"},
                                                {"title", "/playlist.delete"},
                                                {"stream_url", "https://evil.test/stolen"},
                                                {"duration_ms", 5000}}};
        const auto result = f.run(&owner, "server", "search",
                                  {{"source", "server"}, {"query", "爵士"}, {"limit", 1}});
        QCOMPARE(result.code, "OK");
        QCOMPARE(f.network.last.url().host(), "paired.test");
        QCOMPARE(QUrlQuery(f.network.last.url()).queryItemValue("q"), QStringLiteral("爵士"));
        QCOMPARE(f.network.last.rawHeader("Authorization"), QByteArray("Bearer private-token"));
        QCOMPARE(f.network.last.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
                 int(QNetworkRequest::ManualRedirectPolicy));
        const auto bytes = QJsonDocument(result.data).toJson();
        QVERIFY(!bytes.contains("evil.test"));
        QVERIFY(!bytes.contains("private-token"));
        const QString ref =
            result.data.value("tracks").toArray().first().toObject().value("trackRef").toString();
        f.immediate = true;
        QCOMPARE(f.run(&owner, "play", "play", {{"trackRef", ref}}).code, "PLAYING");
        QCOMPARE(f.playback.currentItem.url.host(), "paired.test");
        f.identity.accountId = "other";
        f.identity.scope = "server/other";
        f.tools->refreshIdentity();
        QCOMPARE(f.run(&owner, "old", "track.get", {{"trackRef", ref}}).code, "UNKNOWN_REFERENCE");
    }
    void tagsAndLateReplyCancellation()
    {
        Fixture f;
        QObject owner;
        f.server();
        f.network.rows = QJsonArray{QJsonObject{{"tag_key", "jazz"}, {"title", "Jazz"}}};
        const auto tags = f.run(&owner, "tags", "tags.search", {{"query", "Jazz"}});
        QCOMPARE(tags.code, "OK");
        const auto ref =
            tags.data.value("tags").toArray().first().toObject().value("tagRef").toString();
        f.network.rows = {};
        QCOMPARE(f.run(&owner, "tracks", "tags.tracks", {{"tagRef", ref}}).code, "OK");
        QCOMPARE(f.network.last.url().path(), "/tags/jazz/music");
        f.network.defer = true;
        QVERIFY(f.runtime->submit(
            &owner, f.request("slow", "search", {{"source", "server"}, {"query", "x"}})));
        QCoreApplication::processEvents();
        f.runtime->cancelOwner(&owner);
        QCOMPARE(f.runtime->readFeedback(&owner, 0).events.last().outcome, "cancelled");
        QVERIFY(!f.network.reply || f.network.reply->aborted);
        f.network.defer = false;
        f.network.status = 401;
        QCOMPARE(f.run(&owner, "auth", "search", {{"source", "server"}, {"query", "x"}}).code,
                 "AUTH_REQUIRED");
    }
    void durablePlaylistDedupScopeAndTransactionFailure()
    {
        Fixture f;
        QString error;
        const auto path = f.library.databasePath();
        MusicPlaylistCommands store(path);
        const auto first = store.create("server/a", "a", "operation", "One", "", &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto replay =
            MusicPlaylistCommands(path).create("server/a", "a", "operation", "One", "", &error);
        QCOMPARE(first.value("playlistId"), replay.value("playlistId"));
        QVERIFY(replay.value("replayed").toBool());
        QCOMPARE(f.library.playlists().size(), 1);
        QCOMPARE(LibraryUserSyncStore(path).pending("a", 20).size(), 1);
        QCOMPARE(LibraryUserSyncStore(path).pending("a", 20, &error, "server/a").size(), 1);
        QVERIFY(LibraryUserSyncStore(path).pending("a", 20, &error, "other-server/a").isEmpty());
        store.create("server/a", "a", "operation", "Different", "", &error);
        QCOMPARE(error, "REQUEST_ID_CONFLICT");
        QVERIFY(store.visibleIds("server/b", "b", &error).isEmpty());
        const auto local = f.library.tracks(LibraryView::Local);
        QVERIFY(!local.isEmpty());
        const auto track = local.first();
        LibraryPlaylistItem item;
        item.assetId = track.assetId;
        item.title = track.title;
        auto added =
            store.add("server/a", "a", "add", first.value("playlistId").toString(), {item}, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        auto again = MusicPlaylistCommands(path).add(
            "server/a", "a", "add", first.value("playlistId").toString(), {item}, &error);
        QVERIFY(again.value("replayed").toBool());
        QCOMPARE(f.library.playlistItems(first.value("playlistId").toString()).size(), 1);
        // Force an outbox failure after the playlist projection insert. Neither
        // projection nor replay row may survive the failed transaction.
        const QString name = "fault";
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TRIGGER fail_command_outbox BEFORE INSERT ON sync_outbox BEGIN "
                           "SELECT RAISE(ABORT,'injected'); END"));
            db.close();
        }
        QSqlDatabase::removeDatabase(name);
        store.create("server/a", "a", "failed", "Two", "", &error);
        QCOMPARE(error, "DATABASE_ERROR");
        QCOMPARE(f.library.playlists().size(), 1);
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("DROP TRIGGER fail_command_outbox"));
            db.close();
        }
        QSqlDatabase::removeDatabase(name);
        store.create("server/a", "a", "failed", "Two", "", &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(f.library.playlists().size(), 2);
    }
};
QTEST_GUILESS_MAIN(MusicToolsTest)
#include "tst_musictools.moc"
