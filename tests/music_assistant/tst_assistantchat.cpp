#include "music_assistant/assistantchatruntime.h"
#include "music_commands/musiccommandexecutor.h"
#include "music_commands/musiccommandruntime.h"
#include <QJsonDocument>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <cstring>

class FakeReply final : public QNetworkReply
{
  public:
    FakeReply(const QNetworkRequest &request, QByteArray bytes, int status, int delay,
              QObject *parent)
        : QNetworkReply(parent), m_bytes(std::move(bytes))
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::PostOperation);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        QTimer::singleShot(delay, this, [this] {
            if (m_aborted)
                return;
            emit readyRead();
            setFinished(true);
            emit finished();
        });
    }
    void abort() override
    {
        m_aborted = true;
    }
    qint64 bytesAvailable() const override
    {
        return m_bytes.size() - m_offset + QIODevice::bytesAvailable();
    }

  protected:
    qint64 readData(char *data, qint64 maximum) override
    {
        const qint64 count = qMin(maximum, qint64(m_bytes.size()) - m_offset);
        if (count <= 0)
            return -1;
        std::memcpy(data, m_bytes.constData() + m_offset, size_t(count));
        m_offset += count;
        return count;
    }

  private:
    QByteArray m_bytes;
    qint64 m_offset = 0;
    bool m_aborted = false;
};
class FakeNetwork final : public QNetworkAccessManager
{
  public:
    QList<QByteArray> replies;
    QList<QJsonObject> requests;
    int status = 200, delay = 0;

  protected:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request,
                                 QIODevice *body) override
    {
        requests.append(QJsonDocument::fromJson(body->readAll()).object());
        return new FakeReply(request, replies.isEmpty() ? QByteArray("{}") : replies.takeFirst(),
                             status, delay, this);
    }
};
class FakeExecutor final : public MusicCommandExecutor
{
  public:
    QList<MusicCommandRequest> executed;
    qint64 revision = 7;
    QString playbackState = "paused";
    QString playOutcome = "succeeded", playCode = "PLAYING";
    bool failAtVerification = false;
    int volume = 20;
    bool muted = false, changeVolumeAtVerification = false;
    QString mode = "random";
    bool pageAvailable = true;
    QString contextKey() const override
    {
        return "test";
    }
    qint64 controlRevision() const override
    {
        return revision;
    }
    void execute(QObject *, QObject *, const MusicCommandRequest &request,
                 Completion completion) override
    {
        executed.append(request);
        if (request.command == "app.open") {
            completion(pageAvailable ? "succeeded" : "failed", pageAvailable ? "PAGE_OPENED" : "PAGE_UNAVAILABLE",
                {{"page", request.arguments.value("page")}, {"opened", pageAvailable}});
            return;
        }
        if (request.command == "volume.set" || request.command == "mute.set" || request.command == "mode.set") {
            if (request.expectedControlRevision != revision) { completion("failed", "STALE_CONTEXT", {}); return; }
            if (request.command == "volume.set") volume = request.arguments.value("value").toInt();
            if (request.command == "mute.set") muted = request.arguments.value("muted").toBool();
            if (request.command == "mode.set") mode = request.arguments.value("mode").toString();
            ++revision;
            completion("succeeded", "OK", {{"controlRevision", QString::number(revision)},
                {"playbackSessionId", "1"}, {"state", playbackState}, {"volume", volume},
                {"muted", muted}, {"mode", mode}});
            return;
        }
        if (request.command == "play" && request.expectedControlRevision != revision)
        {
            completion("failed", "SUPERSEDED", {});
            return;
        }
        if (request.command == "play")
        {
            ++revision;
            playbackState = playOutcome == "succeeded" ? "playing" : "failed";
            completion(playOutcome, playCode,
                       {{"controlRevision", QString::number(revision)}, {"state", playbackState},
                        {"playbackSessionId", "1"}, {"title", QStringLiteral("测试歌曲")}});
        }
        else if (request.command == "search")
            completion("succeeded", "OK",
                       {{"tracks", QJsonArray{QJsonObject{{"trackRef", "track-test"},
                                                          {"title", "测试歌曲"}}}}});
        else if (request.command == "playlist.create")
            completion("succeeded", "OK", {{"name", request.arguments.value("name")},
                       {"added", 0}, {"skipped", 0}, {"failed", 0}});
        else
        {
            if (failAtVerification && request.command == "status") playbackState = "failed";
            if (changeVolumeAtVerification && request.command == "status") volume = 7;
            completion("succeeded", "OK",
                       {{"state", playbackState}, {"controlRevision", QString::number(revision)},
                        {"volume", volume}, {"muted", muted}, {"mode", mode},
                        {"playbackSessionId", "1"}, {"title", QStringLiteral("测试歌曲")}});
        }
    }
};
class FakeVideoExecutor final : public MusicCommandExecutor
{
  public:
    QList<MusicCommandRequest> executed;
    qint64 revision = 41;
    int session = 1;
    QString playbackState = "stopped";
    QString writeOutcome = "succeeded", writeCode;
    bool available = true, failAtVerification = false, changeRevisionAtVerification = false;
    bool changeSessionAtVerification = false;
    QJsonObject statusExtra;
    QString contextKey() const override { return "video-test"; }
    qint64 controlRevision() const override { return revision; }
    QJsonObject snapshot() const
    {
        return {{"state", playbackState}, {"title", QStringLiteral("测试视频")},
                {"positionMs", 1000}, {"durationMs", 5000},
                {"controlRevision", QString::number(revision)},
                {"playbackSessionId", QString::number(session)}};
    }
    void execute(QObject *, QObject *, const MusicCommandRequest &request, Completion completion) override
    {
        executed.append(request);
        if (!available) {
            completion("failed", "VIDEO_UNAVAILABLE", {{"state", "unavailable"}});
            return;
        }
        if (request.command == "video.status") {
            if (failAtVerification) playbackState = "failed";
            if (changeRevisionAtVerification) ++revision;
            if (changeSessionAtVerification) ++session;
            auto data = snapshot();
            for (auto it = statusExtra.begin(); it != statusExtra.end(); ++it) data.insert(it.key(), it.value());
            completion("succeeded", "OK", data);
            return;
        }
        if (request.expectedControlRevision != revision) {
            completion("failed", "SUPERSEDED", snapshot());
            return;
        }
        ++revision;
        if (writeOutcome != "succeeded") {
            playbackState = "failed";
            completion(writeOutcome, writeCode, snapshot());
            return;
        }
        if (request.command == "video.play") { playbackState = "playing"; ++session; }
        else if (request.command == "video.resume") playbackState = "playing";
        else if (request.command == "video.pause") playbackState = "paused";
        else if (request.command == "video.stop") playbackState = "stopped";
        completion("succeeded", request.command == "video.open" ? "DIALOG_OPENED" : "OK", snapshot());
    }
};
static QByteArray completion(const QJsonObject &message, const QString &reason = "stop")
{
    return QJsonDocument(
               QJsonObject{{"choices", QJsonArray{QJsonObject{{"message", message},
                                                              {"finish_reason", reason}}}}})
        .toJson();
}
static QByteArray answer(const QString &text = QStringLiteral("嗨～我是小汐，今天也陪你聊聊！"))
{
    return completion({{"role", "assistant"},
                       {"content", QString::fromUtf8(QJsonDocument(QJsonObject{{"reply", text},
                                                                               {"emotion", "happy"},
                                                                               {"bubble", true}})
                                                         .toJson(QJsonDocument::Compact))}});
}
static QByteArray tool(const QString &name, const QString &arguments = "{}",
                       const QString &id = "call-test")
{
    return completion(
        {{"role", "assistant"},
         {"content", QJsonValue::Null},
         {"tool_calls", QJsonArray{QJsonObject{
                            {"id", id},
                            {"type", "function"},
                            {"function", QJsonObject{{"name", name}, {"arguments", arguments}}}}}}},
        "tool_calls");
}
static AssistantModelConfig config()
{
    AssistantModelConfig config;
    config.keyReader = [] { return QStringLiteral("test-secret-never-persist"); };
    config.turnTimeoutMs = 2000;
    return config;
}

class AssistantChatTest : public QObject
{
    Q_OBJECT
  private slots:
    void commonControlsRequirePositiveCurrentIntent()
    {
        for (const auto& entry : QList<QPair<QString, QString>>{
            {QStringLiteral("下一首"), "next"}, {QStringLiteral("帮我切到上一首"), "previous"},
            {QStringLiteral("把音量调到40"), "volume.set"}, {QStringLiteral("声音小一点"), "volume.set"},
            {QStringLiteral("取消静音"), "mute.set"}, {QStringLiteral("开启静音"), "mute.set"},
            {QStringLiteral("切换到单曲循环"), "mode.set"}, {QStringLiteral("随机播放"), "mode.set"},
            {QStringLiteral("打开软件设置"), "app.open"}, {QStringLiteral("进入服务器页面"), "app.open"}})
            QCOMPARE(AssistantChatRuntime::allowedWrites(entry.first), QSet<QString>{entry.second});
        for (const auto& text : QStringList{QStringLiteral("不要切下一首"), QStringLiteral("别调音量"),
            QStringLiteral("不切换到单曲循环"), QStringLiteral("别打开设置"), QStringLiteral("如果我说下一首"),
            QStringLiteral("她说“打开设置”"), QStringLiteral("怎么取消静音"), QStringLiteral("解释音量设置"),
            QStringLiteral("请播放视频 https://media.test/movie.mp4，然后不要静音")}) {
            const auto allowed = AssistantChatRuntime::allowedWrites(text);
            QVERIFY2(!allowed.contains("next") && !allowed.contains("volume.set") && !allowed.contains("mute.set")
                && !allowed.contains("mode.set") && !allowed.contains("app.open"), qPrintable(text));
        }
    }
    void volumeChangesAreVerifiedWithoutStartingPlayback()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_volume_set", "{\"value\":42}"), answer(QStringLiteral("已经播放！"))};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
            [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(QStringLiteral("把音量调到42")));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.executed.size(), 2);
        QCOMPARE(executor.executed.last().command, "status");
        QCOMPARE(executor.playbackState, "paused");
        const auto reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains(QStringLiteral("42%")));
        QVERIFY(reply.contains(QStringLiteral("操作已确认")));
        QVERIFY(!reply.contains(QStringLiteral("已经播放")));
    }
    void changedVolumeIsNotReportedAsConfirmed()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_volume_set", "{\"value\":42}"), answer()};
        FakeExecutor executor;
        executor.changeVolumeAtVerification = true;
        MusicCommandRuntime commands([] { return QJsonObject{}; }); commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
            [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(QStringLiteral("音量调到42")));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        const auto reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains(QStringLiteral("不能确认")));
        QVERIFY(reply.contains(QStringLiteral("7%")));
        QVERIFY(!reply.contains(QStringLiteral("操作已确认")));
    }
    void pageOpeningRequiresHostReceipt()
    {
        for (const bool available : {false, true}) {
            QTemporaryDir directory;
            FakeNetwork network;
            network.replies = {answer(QStringLiteral("已打开设置")),
                tool("music_app_open", "{\"page\":\"settings\"}"), answer(QStringLiteral("已打开设置"))};
            FakeExecutor executor; executor.pageAvailable = available;
            MusicCommandRuntime commands([] { return QJsonObject{}; }); commands.setExecutor(&executor);
            AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                [&] { return executor.revision; }, nullptr, config(), &network);
            QVERIFY(chat.sendMessage(QStringLiteral("打开软件设置")));
            QTRY_VERIFY(!chat.chatState().value("busy").toBool());
            QCOMPARE(executor.executed.size(), 1);
            QCOMPARE(executor.executed.first().command, "app.open");
            const auto reply = chat.history().last().toObject().value("reply").toString();
            QCOMPARE(reply.contains(QStringLiteral("已打开")), available);
        }
    }
    void modelControlArgumentsMustMatchCurrentRequest()
    {
        struct Case { QString input, command, json; bool readStatus, accepted; };
        const QList<Case> cases{
            {QStringLiteral("打开设置"), "app.open", R"({"page":"server"})", false, false},
            {QStringLiteral("打开设置，别打开服务器"), "app.open", R"({"page":"server"})", false, false},
            {QStringLiteral("打开服务器设置"), "app.open", R"({"page":"settings"})", false, false},
            {QStringLiteral("打开服务器设置"), "app.open", R"({"page":"server"})", false, true},
            {QStringLiteral("把音量调到42"), "volume.set", R"({"value":100})", false, false},
            {QStringLiteral("把音量调到三十"), "volume.set", R"({"value":30})", false, true},
            {QStringLiteral("声音小一点"), "volume.set", R"({"value":15})", false, false},
            {QStringLiteral("声音小一点"), "volume.set", R"({"value":15})", true, true},
            {QStringLiteral("声音小一点"), "volume.set", R"({"value":100})", true, false},
            {QStringLiteral("声音小一点"), "volume.set", R"({"value":0})", true, false},
            {QStringLiteral("声音大一点"), "volume.set", R"({"value":25})", true, true},
            {QStringLiteral("取消静音"), "mute.set", R"({"muted":true})", false, false},
            {QStringLiteral("取消静音"), "mute.set", R"({"muted":false})", false, true},
            {QStringLiteral("开启静音"), "mute.set", R"({"muted":true})", false, true},
            {QStringLiteral("单曲循环"), "mode.set", R"({"mode":"random"})", false, false},
            {QStringLiteral("单曲循环"), "mode.set", R"({"mode":"repeat-one"})", false, true}};
        for (const auto& entry : cases) {
            QTemporaryDir directory;
            FakeNetwork network;
            if (entry.readStatus) network.replies.append(tool("music_status"));
            QString function = entry.command;
            function.replace('.', '_');
            network.replies.append(tool("music_" + function, entry.json));
            network.replies.append(answer());
            FakeExecutor executor;
            MusicCommandRuntime commands([] { return QJsonObject{}; }); commands.setExecutor(&executor);
            AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                [&] { return executor.revision; }, nullptr, config(), &network);
            QVERIFY(chat.sendMessage(entry.input));
            QTRY_VERIFY(!chat.chatState().value("busy").toBool());
            int writes = 0;
            for (const auto& executed : executor.executed)
                if (executed.command == entry.command) ++writes;
            QVERIFY2(writes == (entry.accepted ? 1 : 0), qPrintable(entry.input + " " + entry.json));
        }
    }
    void relativeVolumeCannotAccumulateBeyondOneSmallAdjustment()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_status"), tool("music_volume_set", R"({"value":15})"),
            tool("music_status"), tool("music_volume_set", R"({"value":5})"), answer()};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; }); commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
            [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(QStringLiteral("声音小一点")));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.volume, 15);
    }
    void legacyHistoryMigratesWithoutLosingDialogue()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("legacy.sqlite");
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE", "legacy-presence-test");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec("CREATE TABLE chat_turns(id TEXT PRIMARY KEY,user_text TEXT NOT NULL,"
                "reply TEXT NOT NULL DEFAULT '',emotion TEXT NOT NULL DEFAULT 'none',"
                "bubble INTEGER NOT NULL DEFAULT 0,state TEXT NOT NULL,created_utc TEXT NOT NULL)"));
            QVERIFY(query.exec("INSERT INTO chat_turns VALUES('old','hello','hi','happy',1,'complete','2026-09-23T00:00:00Z')"));
        }
        QSqlDatabase::removeDatabase("legacy-presence-test");
        {
            ChatHistoryStore readOnly(path, false);
            QCOMPARE(readOnly.history().first().toObject().value("kind").toString(), "user");
        }
        ChatHistoryStore migrated(path, true);
        QVERIFY(migrated.writable());
        QCOMPARE(migrated.history().first().toObject().value("reply").toString(), "hi");
        QVERIFY(migrated.beginTurn("new", "hidden", "heartbeat"));
        QVERIFY(migrated.finishTurn("new", "miss you", "happy", true, "complete", "cheer"));
        QCOMPARE(migrated.history().last().toObject().value("action").toString(), "cheer");
    }

    void heartbeatIsHiddenReadOnlyAndRemembersThePast()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("chat.sqlite");
        {
            ChatHistoryStore memory(path, true);
            QVERIFY(memory.beginTurn("old", "我喜欢爵士"));
            QVERIFY(memory.finishTurn("old", "记住啦", "happy", true, "complete"));
        }
        FakeNetwork network;
        network.replies = {completion({{"role","assistant"}, {"reasoning_content","private-thinking"},
            {"content", "{\"reply\":\"理理我嘛～\",\"emotion\":\"happy\",\"bubble\":false,\"action\":\"cheer\"}"}})};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, path, true, {}, nullptr, config(), &network);
        QVERIFY(chat.sendIdleHeartbeat());
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        const auto turn = chat.history().last().toObject();
        QCOMPARE(turn.value("state").toString(), "complete");
        QCOMPARE(turn.value("kind").toString(), "heartbeat");
        QVERIFY(turn.value("user").toString().isEmpty());
        QCOMPARE(turn.value("action").toString(), "cheer");
        QVERIFY(turn.value("bubble").toBool());
        const auto request = network.requests.first();
        QVERIFY(request.value("enable_thinking").toBool());
        QVERIFY(!request.contains("tools"));
        QVERIFY(QJsonDocument(request).toJson().contains(QStringLiteral("我喜欢爵士").toUtf8()));
        QVERIFY(executor.executed.isEmpty());
        ChatHistoryStore archive(path, false);
        QVERIFY(!QJsonDocument(archive.history()).toJson().contains("private-thinking"));
        QCOMPARE(archive.context().at(2).toObject().value("role").toString(), "system");
    }

    void thinkingSurvivesToolsButNotDurableHistory()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        auto first = QJsonDocument::fromJson(tool("music_status")).object();
        auto choices = first.value("choices").toArray();
        auto choice = choices.first().toObject();
        auto message = choice.value("message").toObject();
        message.insert("reasoning_content", "private-tool-thought");
        choice.insert("message",message); choices[0] = choice; first.insert("choices",choices);
        network.replies = {QJsonDocument(first).toJson(), answer("查好了～")};
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        FakeExecutor executor; commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands,directory.filePath("chat.sqlite"),true,{},nullptr,config(),&network);
        QVERIFY(chat.sendMessage("查询状态"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(QJsonDocument(network.requests.last()).toJson().contains("private-tool-thought"));
        QVERIFY(!QJsonDocument(chat.history()).toJson().contains("private-tool-thought"));
    }

    void heartbeatCannotRunToolsAndUserMessageSupersedesIt()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        FakeExecutor executor; commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands,directory.filePath("chat.sqlite"),true,{},nullptr,config(),&network);
        network.replies = {tool("music_play", "{\"trackRef\":\"track-test\"}")};
        QVERIFY(chat.sendIdleHeartbeat());
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(executor.executed.isEmpty());
        QCOMPARE(chat.history().last().toObject().value("state").toString(),"error");
        network.delay = 100;
        network.replies = {answer("过期的撒娇"), answer("你好呀")};
        QVERIFY(chat.sendIdleHeartbeat());
        QVERIFY(chat.sendMessage("我回来了"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(chat.history().at(1).toObject().value("state").toString(),"cancelled");
        QCOMPARE(chat.history().last().toObject().value("reply").toString(),QStringLiteral("你好呀"));
    }

    void replyActionsAreAnAllowlist()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {completion({{"content", "{\"reply\":\"hi\",\"action\":\"/play\"}"}})};
        AssistantChatRuntime chat(nullptr,directory.filePath("chat.sqlite"),true,{},nullptr,config(),&network);
        QVERIFY(chat.sendMessage("你好"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(chat.history().last().toObject().value("action").toString(),"none");
    }

    void historySurvivesRestartAndDoesNotReplayInterruptedTurns()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("chat.sqlite");
        {
            ChatHistoryStore store(path, true);
            QVERIFY(store.beginTurn("1", "你好"));
            QVERIFY(store.finishTurn("1", "嗨～", "happy", true, "complete"));
            QVERIFY(store.beginTurn("2", "播放测试歌"));
        }
        ChatHistoryStore reopened(path, true);
        QCOMPARE(reopened.history().size(), 2);
        QCOMPARE(reopened.history().last().toObject().value("state").toString(), "cancelled");
        QCOMPARE(reopened.context().size(), 2);
        const auto assistantContext =
            reopened.context().last().toObject().value("content").toString();
        QCOMPARE(
            QJsonDocument::fromJson(assistantContext.toUtf8()).object().value("reply").toString(),
            QStringLiteral("嗨～"));
        QVERIFY(!QJsonDocument(reopened.context()).toJson().contains("播放测试歌"));
        ChatHistoryStore readOnly(path, false);
        QVERIFY(!readOnly.beginTurn("3", "不可写"));
        QCOMPARE(readOnly.history().size(), 2);
    }
    void ordinaryChatPersistsAndHasNoPlaybackTools()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {answer()};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(
            &commands, directory.filePath("chat.sqlite"), true, [&] { return executor.revision; },
            nullptr, config(), &network);
        QVERIFY(chat.sendMessage("你好，今天有点累，只想和你聊天"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(chat.history().last().toObject().value("state").toString(), "complete");
        QVERIFY(executor.executed.isEmpty());
        for (const auto &value : network.requests.first().value("tools").toArray())
            QVERIFY(value.toObject().value("function").toObject().value("name") != "music_play");
        QVERIFY(!QJsonDocument(chat.history()).toJson().contains("test-secret"));
        network.replies = {answer("记得呀～")};
        QVERIFY(chat.sendMessage("你还记得上一句吗"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(network.requests.last().value("messages").toArray().size(), 6);
    }
    void restartHidesArchiveButKeepsItAsBoundedModelMemory()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath("chat.sqlite");
        {
            ChatHistoryStore archive(path, true);
            QVERIFY(archive.beginTurn("old", "我喜欢爵士音乐"));
            QVERIFY(archive.finishTurn("old", "记住啦～", "happy", true, "complete"));
        }
        FakeNetwork network;
        network.replies = {answer("记得你喜欢爵士～")};
        QString greetingId;
        {
            AssistantChatRuntime chat(nullptr, path, true, {}, nullptr, config(), &network);
            QVERIFY(chat.history().isEmpty());
            const auto greeting = chat.chatState().value("greeting").toObject();
            greetingId = greeting.value("id").toString();
            QVERIFY(!greetingId.isEmpty());
            QVERIFY(!greeting.value("reply").toString().isEmpty());
            QVERIFY(!greeting.value("createdUtc").toString().isEmpty());
            QVERIFY(network.requests.isEmpty()); // Local greeting costs no API request.
            QVERIFY(chat.sendMessage("你记得我喜欢什么音乐吗"));
            QTRY_VERIFY(!chat.chatState().value("busy").toBool());
            QCOMPARE(chat.history().size(), 1);
            QCOMPARE(chat.history().first().toObject().value("user").toString(),
                     QStringLiteral("你记得我喜欢什么音乐吗"));
            const auto request = QJsonDocument(network.requests.first()).toJson();
            QVERIFY(request.contains(QStringLiteral("我喜欢爵士音乐").toUtf8()));
            QVERIFY(request.contains(QStringLiteral("历史对话 UTC").toUtf8()));
            QVERIFY(request.contains(QStringLiteral("当前新请求").toUtf8()));
            QVERIFY(!request.contains(greeting.value("reply").toString().toUtf8()));
        }
        {
            auto noKey = config();
            noKey.keyReader = [] { return QString(); };
            AssistantChatRuntime restarted(nullptr, path, false, {}, nullptr, noKey, &network);
            QVERIFY(restarted.history().isEmpty());
            QVERIFY(restarted.chatState().value("greeting").toObject().value("id").toString() != greetingId);
            QCOMPARE(network.requests.size(), 1); // Restart/read-only/missing-key still need no API.
        }
        ChatHistoryStore archive(path, false);
        QCOMPARE(archive.history().size(), 2);
        QVERIFY(!archive.history().first().toObject().value("createdUtc").toString().isEmpty());
        QCOMPARE(archive.context(16000, true).size(), 5); // One timestamp range for both pairs.
    }
    void identicalRequestsInNewTurnsExecuteAgain()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return executor.revision; }, nullptr, config(), &network);
        for (int i = 0; i < 2; ++i)
        {
            network.replies = {tool("music_play", "{\"trackRef\":\"track-test\"}"),
                               tool("music_play", "{\"trackRef\":\"track-test\"}", "duplicate"),
                               answer("正在播放～")};
            QVERIFY(chat.sendMessage("播放测试歌曲"));
            QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        }
        QList<MusicCommandRequest> plays;
        for (const auto &request : executor.executed)
            if (request.command == "play") plays.append(request);
        QCOMPARE(plays.size(), 2); // One execution per turn, duplicates within a turn still collapse.
        QVERIFY(plays.at(0).turnId != plays.at(1).turnId);
        QVERIFY(plays.at(0).requestId != plays.at(1).requestId);
        const auto first = network.requests.at(0).value("messages").toArray();
        const auto second = network.requests.at(3).value("messages").toArray();
        QCOMPARE(first.first(), second.first()); // Stable persona prefix remains reusable.
        QVERIFY(first.at(first.size()-2) != second.at(second.size()-2));
        QCOMPARE(first.last(), second.last()); // Same user request, distinct current-turn marker.
    }
    void unsolicitedToolCannotPlayDuringChat()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_play", "{\"trackRef\":\"track-test\"}"), answer()};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(
            &commands, directory.filePath("chat.sqlite"), true, [] { return 7; }, nullptr, config(),
            &network);
        QVERIFY(chat.sendMessage("你好呀"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.executed.size(), 1);
        QCOMPARE(executor.executed.first().command, "status");
        QCOMPARE(network.requests.size(), 2);
        QVERIFY(QJsonDocument(network.requests.last()).toJson().contains("USER_INTENT_REQUIRED"));
    }
    void searchThenPlayReadsActualFeedbackAndDeduplicatesWrites()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_search", "{\"source\":\"server\",\"query\":\"测试\"}"),
                           tool("music_play", "{\"trackRef\":\"track-test\"}"),
                           tool("music_play", "{\"trackRef\":\"track-test\"}", "duplicate"),
                           answer("测试歌曲正在播放～")};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(
            &commands, directory.filePath("chat.sqlite"), true, [&] { return executor.revision; },
            nullptr, config(), &network);
        QVERIFY(chat.sendMessage("帮我搜索并播放测试歌曲"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.executed.size(), 3);
        QCOMPARE(executor.executed.at(1).command, "play");
        QCOMPARE(executor.executed.at(1).expectedControlRevision, qint64(7));
        QCOMPARE(executor.executed.last().command, "status");
        const auto messages = network.requests.last().value("messages").toArray();
        QVERIFY(messages.last().toObject().value("content").toString().contains("playing"));
        QCOMPARE(chat.history().last().toObject().value("state").toString(), "complete");
    }
    void skippedPlaybackIsRecoveredBeforePublishingSuccess()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {answer("《山海》正在播放中～"),
                           tool("music_search", "{\"source\":\"local\",\"query\":\"测试歌曲\"}"),
                           tool("music_play", "{\"trackRef\":\"track-test\"}"),
                           answer("另一首不存在的歌曲正在播放～")};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage("播放本地歌曲《测试歌曲》"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.executed.size(), 3);
        QCOMPARE(executor.executed.at(1).command, "play");
        QCOMPARE(executor.executed.last().command, "status");
        QCOMPARE(network.requests.at(1).value("tool_choice").toString(), "required");
        const auto reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains("操作已确认"));
        QVERIFY(reply.contains("测试歌曲"));
        QVERIFY(!reply.contains("不存在"));
        QVERIFY(!QJsonDocument(chat.history()).toJson().contains(QStringLiteral("山海").toUtf8()));
    }
    void repeatedInventedSuccessCannotReachChat()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {answer("已经开始播放了～"), answer("正在播放《山海》～")};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage("播放本地歌曲《山海》"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(network.requests.size(), 2);
        QCOMPARE(executor.executed.size(), 1);
        QCOMPARE(executor.executed.first().command, "status");
        const auto reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains("没有提交"));
        QVERIFY(!reply.contains("正在播放"));
    }
    void failedPlaybackCannotBeRewrittenAsSuccess_data()
    {
        QTest::addColumn<QString>("outcome");
        QTest::addColumn<QString>("code");
        QTest::newRow("failed") << "failed" << "PLAYBACK_FAILED";
        QTest::newRow("timeout") << "timed_out" << "TIMEOUT";
        QTest::newRow("superseded") << "superseded" << "SUPERSEDED";
    }
    void failedPlaybackCannotBeRewrittenAsSuccess()
    {
        QFETCH(QString, outcome);
        QFETCH(QString, code);
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_play", "{\"trackRef\":\"track-test\"}"),
                           answer("已经播放成功，跟着音乐一起摇摆吧～")};
        FakeExecutor executor;
        executor.playOutcome = outcome;
        executor.playCode = code;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage("播放测试歌曲"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.executed.size(), 2);
        QCOMPARE(executor.executed.last().command, "status");
        QCOMPARE(network.requests.size(), 2); // Failed writes must never be retried.
        const auto reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains("未成功"));
        QVERIFY(!reply.contains("已经播放成功"));
    }
    void stateChangesWhileModelIsSpeakingInvalidateSuccess()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_play", "{\"trackRef\":\"track-test\"}"), answer("正在播放～")};
        FakeExecutor executor;
        executor.failAtVerification = true;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage("播放测试歌曲"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        const auto reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains("播放失败"));
        QVERIFY(!reply.contains("正在播放"));
    }
    void chatCannotInventPlaybackOrGainWritePermission()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {answer("正在播放《山海》～")};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage("你好呀"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(network.requests.size(), 1);
        QCOMPARE(executor.executed.size(), 1);
        QCOMPARE(executor.executed.first().command, "status");
        QVERIFY(!chat.history().last().toObject().value("reply").toString().contains("正在播放"));
    }
    void negativePlaybackRemarkDoesNotReplaceOrdinaryReply()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        const QString reply = QStringLiteral("今天就陪你聊聊天，还没有开始播放歌曲哦～");
        network.replies = {answer(reply)};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage("今天陪我聊聊"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(chat.history().last().toObject().value("reply").toString(), reply);
        QVERIFY(executor.executed.isEmpty());
    }
    void mixedPlaylistAndPlaybackKeepBothActualResults()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_playlist_create", "{\"name\":\"Evening\"}"),
                           tool("music_play", "{\"trackRef\":\"track-test\"}"),
                           answer("歌单已创建，正在播放～")};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return executor.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage("创建一个 Evening 歌单，并播放测试歌曲"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        const auto reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains("已创建歌单《Evening》"));
        QVERIFY(reply.contains("正在播放《测试歌曲》"));
    }
    void malformedArgumentsNeverExecute()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_play", "{\"trackRef\":"), answer()};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(
            &commands, directory.filePath("chat.sqlite"), true, [] { return 7; }, nullptr, config(),
            &network);
        QVERIFY(chat.sendMessage("播放测试歌曲"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.executed.size(), 1);
        QCOMPARE(executor.executed.first().command, "status");
    }
    void manualPlaybackChangeInvalidatesModelIntent()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.delay = 30;
        network.replies = {tool("music_play", "{\"trackRef\":\"track-test\"}"),
                           answer("播放器状态变了，请重新确认要播放的歌。")};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(
            &commands, directory.filePath("chat.sqlite"), true, [&] { return executor.revision; },
            nullptr, config(), &network);
        QVERIFY(chat.sendMessage("播放测试歌曲"));
        executor.revision = 8; // The human used the transport while the model was thinking.
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.revision, qint64(8));
        QVERIFY(QJsonDocument(network.requests.last()).toJson().contains("SUPERSEDED"));
    }
    void deadlineCancelsSlowProvider()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.delay = 200;
        network.replies = {answer()};
        auto shortDeadline = config();
        shortDeadline.turnTimeoutMs = 20;
        AssistantChatRuntime chat(nullptr, directory.filePath("chat.sqlite"), true, {}, nullptr,
                                  shortDeadline, &network);
        QVERIFY(chat.sendMessage("你好"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(chat.history().last().toObject().value("state").toString(), "error");
        QTest::qWait(220);
        QCOMPARE(chat.history().last().toObject().value("state").toString(), "error");
    }
    void cancellationDropsLateReplyAndKeepsDraftAdmission()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.delay = 80;
        network.replies = {answer(), answer("新回复")};
        AssistantChatRuntime chat(nullptr, directory.filePath("chat.sqlite"), true, {}, nullptr,
                                  config(), &network);
        QVERIFY(chat.sendMessage("第一句"));
        QString error;
        QVERIFY(!chat.sendMessage("未提交的草稿", &error));
        QVERIFY(!error.isEmpty());
        chat.cancelReply();
        QVERIFY(chat.sendMessage("新的一句"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(chat.history().size(), 2);
        QCOMPARE(chat.history().first().toObject().value("state").toString(), "cancelled");
        QCOMPARE(chat.history().last().toObject().value("reply").toString(),
                 QStringLiteral("新回复"));
    }
    void errorsAreRedactedAndNeverRetried()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.status = 401;
        network.replies = {"secret-key-and-private-prompt"};
        AssistantChatRuntime chat(nullptr, directory.filePath("chat.sqlite"), true, {}, nullptr,
                                  config(), &network);
        QVERIFY(chat.sendMessage("你好"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(network.requests.size(), 1);
        QVERIFY(!QJsonDocument(chat.history()).toJson().contains("secret-key"));
        QCOMPARE(chat.history().last().toObject().value("state").toString(), "error");
    }
    void missingKeyDoesNotSendOrPersist()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        auto missing = config();
        missing.keyReader = [] { return QString(); };
        AssistantChatRuntime chat(nullptr, directory.filePath("chat.sqlite"), true, {}, nullptr,
                                  missing, &network);
        QString error;
        QVERIFY(!chat.sendMessage("你好", &error));
        QVERIFY(error.contains("TalkModel Api"));
        QVERIFY(network.requests.isEmpty());
        QVERIFY(chat.history().isEmpty());
    }
    void toolBudgetStopsLoops()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        for (int i = 0; i < 9; ++i)
            network.replies.append(tool("music_status"));
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true, {}, nullptr,
                                  config(), &network);
        QVERIFY(chat.sendMessage("查看状态"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(network.requests.size(), 9);
        QCOMPARE(chat.history().last().toObject().value("state").toString(), "error");
    }
    void negativeAndPlaylistIntentRemainSeparate()
    {
        QVERIFY(AssistantChatRuntime::allowedWrites("不要播放音乐，只聊聊天").isEmpty());
        QVERIFY(AssistantChatRuntime::allowedWrites("不播放音乐").isEmpty());
        QVERIFY(AssistantChatRuntime::allowedWrites("如果我说播放会怎么样").isEmpty());
        const auto writes = AssistantChatRuntime::allowedWrites("创建一个夜晚歌单");
        QVERIFY(writes.contains("playlist.create"));
        QVERIFY(!writes.contains("play"));
        QVERIFY(AssistantChatRuntime::allowedWrites("暂停播放").contains("pause"));
        QVERIFY(!AssistantChatRuntime::allowedWrites("暂停播放").contains("play"));
        const auto bulk = AssistantChatRuntime::allowedWrites(
            QStringLiteral("请把周杰伦歌曲创建成歌单，命名为《周杰伦精选》。不要播放。"));
        QVERIFY(bulk.contains("playlist.create"));
        QVERIFY(!bulk.contains("play"));
        const auto add = AssistantChatRuntime::allowedWrites(
            QStringLiteral("把这个专辑的歌曲加入歌单“晚安”，不要播放"));
        QVERIFY(add.contains("playlist.addselection"));
        QVERIFY(!add.contains("play"));
        QVERIFY(
            AssistantChatRuntime::allowedWrites(QStringLiteral("她说“创建一个歌单”")).isEmpty());
        QVERIFY(AssistantChatRuntime::allowedWrites(QStringLiteral("播放“晴天”")).contains("play"));
    }
    void playlistCreationSynonymsRespectUserIntent()
    {
        const auto actual = AssistantChatRuntime::allowedWrites(
            QStringLiteral("创造一个本地歌单，将本地草东没有派对的歌曲都放入该歌单"));
        QVERIFY(actual.contains("playlist.create"));
        QVERIFY(actual.contains("playlist.addselection"));
        QVERIFY(!actual.contains("play"));
        for (const auto &verb : QStringList{"创建", "创造", "新建", "建立", "生成", "制作",
                                            "建一个", "做一个"})
        {
            QVERIFY2(AssistantChatRuntime::allowedWrites("帮我" + verb + "本地歌单")
                         .contains("playlist.create"), qPrintable(verb));
            for (const auto &prefix : QStringList{"不要", "别", "不", "如果我想"})
                QVERIFY2(!AssistantChatRuntime::allowedWrites(prefix + verb + "歌单")
                              .contains("playlist.create"), qPrintable(prefix + verb));
        }
        QVERIFY(AssistantChatRuntime::allowedWrites("她说“创造一个歌单”").isEmpty());
    }
    void malformedFinalReplyRepairCannotRepeatMusicActions()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {
            tool("music_play", "{\"trackRef\":\"track-test\"}"),
            completion({{"role", "assistant"}, {"content", "{\"message\":\"Done\"}"}}),
            answer("正在播放～")};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(
            &commands, directory.filePath("chat.sqlite"), true, [] { return 7; }, nullptr, config(),
            &network);
        QVERIFY(chat.sendMessage("播放测试歌曲"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(executor.executed.size(), 2); // One play plus the host's final status check.
        QCOMPARE(network.requests.size(), 3);
        QVERIFY(!network.requests.last().contains("tools"));
        QCOMPARE(chat.history().last().toObject().value("state").toString(), "complete");
    }
    void toolCallsDuringFormatRepairAreRejected()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {completion({{"role", "assistant"}, {"content", "{}"}}),
                           tool("music_play", "{\"trackRef\":\"track-test\"}")};
        FakeExecutor executor;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(
            &commands, directory.filePath("chat.sqlite"), true, [] { return 7; }, nullptr, config(),
            &network);
        QVERIFY(chat.sendMessage("播放测试歌曲"));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(executor.executed.isEmpty());
        QCOMPARE(network.requests.size(), 2);
        QCOMPARE(chat.history().last().toObject().value("state").toString(), "error");
    }
    void videoIntentsStaySeparateFromMusic()
    {
        const QList<QPair<QString, QString>> cases{
            {QStringLiteral("播放这个视频 https://media.test/clip.mp4"), "video.play"},
            {QStringLiteral("播放 D:\\视频\\a.mp4"), "video.play"},
            {QStringLiteral("播放 ./视频/片段.avi"), "video.play"},
            {QStringLiteral("暂停视频"), "video.pause"},
            {QStringLiteral("继续播放MV"), "video.resume"},
            {QStringLiteral("停止视频"), "video.stop"},
            {QStringLiteral("打开本地视频"), "video.open"}};
        for (const auto &entry : cases)
            QCOMPARE(AssistantChatRuntime::allowedWrites(entry.first), QSet<QString>{entry.second});
        for (const auto &text : {QStringLiteral("不要播放视频 https://media.test/clip.mp4"),
                                 QStringLiteral("不暂停视频"), QStringLiteral("别打开本地视频"),
                                 QStringLiteral("她说“播放视频 https://media.test/clip.mp4”"),
                                 QStringLiteral("如果我说暂停视频会怎样"),
                                 QStringLiteral("我喜欢播放视频 https://media.test/clip.mp4"),
                                 QStringLiteral("聊聊这个视频 https://media.test/clip.mp4")})
            QVERIFY2(AssistantChatRuntime::allowedWrites(text).isEmpty(), qPrintable(text));
        QCOMPARE(AssistantChatRuntime::allowedWrites(QStringLiteral("播放《晴天》")), QSet<QString>{"play"});
        QCOMPARE(AssistantChatRuntime::allowedWrites(QStringLiteral("暂停播放")), QSet<QString>{"pause"});
        QCOMPARE(AssistantChatRuntime::allowedWrites(QStringLiteral("继续播放音乐")), QSet<QString>{"resume"});
        QCOMPARE(AssistantChatRuntime::allowedWrites(QStringLiteral("停止音乐")), QSet<QString>{"stop"});
    }

    void videoPlayUsesOnlyThisTurnsExactSource_data()
    {
        QTest::addColumn<QString>("source");
        QTest::addColumn<QString>("user");
        const QString url = "https://media.test/MV%20clip.mp4?token=a%2Bb%2Fc%3D;part=1&x=2";
        QTest::newRow("signed URL") << url << QStringLiteral("播放这个视频 ") + url;
        const QString local = QStringLiteral("D:\\视频\\a.mp4");
        QTest::newRow("Windows path") << local << QStringLiteral("播放 ") + local;
        const QString spaced = QStringLiteral("D:\\视频\\我的 MV.mp4");
        QTest::newRow("quoted path") << spaced << QStringLiteral("播放这个视频“%1”").arg(spaced);
        const QString relative = QStringLiteral("./视频/片段.avi");
        QTest::newRow("relative path") << relative << QStringLiteral("播放 ") + relative;
    }
    void videoPlayUsesOnlyThisTurnsExactSource()
    {
        QFETCH(QString, source);
        QFETCH(QString, user);
        QTemporaryDir directory;
        FakeNetwork network;
        const QString arguments = QString::fromUtf8(QJsonDocument(QJsonObject{{"source", source}}).toJson(QJsonDocument::Compact));
        network.replies = {tool("music_video_play", arguments), answer("视频已播放成功～")};
        FakeExecutor music;
        FakeVideoExecutor video;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&music);
        commands.setVideoExecutor(&video);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [] { return 999; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(user));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(music.executed.isEmpty());
        QCOMPARE(video.executed.size(), 2);
        QCOMPARE(video.executed.first().command, "video.play");
        QCOMPARE(video.executed.first().arguments.value("source").toString(), source);
        QCOMPARE(video.executed.first().expectedControlRevision, qint64(41));
        QCOMPARE(video.executed.last().command, "video.status");
        const QByteArray tools = QJsonDocument(network.requests.first().value("tools").toArray()).toJson();
        QVERIFY(tools.contains("music_video_play"));
        QVERIFY(!tools.contains("\"music_play\""));
        const QString reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains(QStringLiteral("操作已确认")));
        QVERIFY(reply.contains(QStringLiteral("视频播放器当前正在播放《测试视频》")));
        QVERIFY(!reply.contains(QStringLiteral("歌曲")));
    }

    void videoTransportAndFileDialogUseTheirOwnReceipts_data()
    {
        QTest::addColumn<QString>("user");
        QTest::addColumn<QString>("command");
        QTest::addColumn<QString>("state");
        QTest::newRow("pause") << QStringLiteral("暂停视频") << QStringLiteral("video.pause") << QStringLiteral("paused");
        QTest::newRow("resume") << QStringLiteral("继续播放MV") << QStringLiteral("video.resume") << QStringLiteral("playing");
        QTest::newRow("stop") << QStringLiteral("停止视频") << QStringLiteral("video.stop") << QStringLiteral("stopped");
        QTest::newRow("open") << QStringLiteral("打开本地视频") << QStringLiteral("video.open") << QStringLiteral("stopped");
    }
    void videoTransportAndFileDialogUseTheirOwnReceipts()
    {
        QFETCH(QString, user);
        QFETCH(QString, command);
        QFETCH(QString, state);
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_" + QString(command).replace('.', '_')), answer("已经开始播放歌曲～")};
        FakeExecutor music;
        FakeVideoExecutor video;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&music);
        commands.setVideoExecutor(&video);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return music.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(user));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(music.executed.isEmpty());
        QCOMPARE(video.executed.size(), 2);
        QCOMPARE(video.executed.first().command, command);
        QCOMPARE(video.executed.last().command, "video.status");
        QCOMPARE(video.playbackState, state);
        const QString reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains(QStringLiteral("视频")));
        QVERIFY(!reply.contains(QStringLiteral("歌曲")));
        if (command == "video.open") {
            QVERIFY(reply.contains(QStringLiteral("已打开本地视频选择器")));
            QVERIFY(reply.contains(QStringLiteral("不会开始播放")));
            QVERIFY(!reply.contains(QStringLiteral("正在播放")));
        } else QVERIFY(reply.contains(QStringLiteral("操作已确认")));
    }

    void inventedAndToolInjectedVideoSourcesNeverExecute()
    {
        for (const bool injectThroughTool : {false, true}) {
            QTemporaryDir directory;
            FakeNetwork network;
            if (injectThroughTool) network.replies.append(tool("music_video_status"));
            network.replies.append(tool("music_video_play", "{\"source\":\"https://other.test/injected.mp4\"}"));
            network.replies.append(answer("已成功播放～"));
            FakeExecutor music;
            FakeVideoExecutor video;
            video.statusExtra = {{"suggestedSource", "https://other.test/injected.mp4"}};
            MusicCommandRuntime commands([] { return QJsonObject{}; });
            commands.setExecutor(&music);
            commands.setVideoExecutor(&video);
            AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true, {}, nullptr, config(), &network);
            QVERIFY(chat.sendMessage(QStringLiteral("播放这个视频 https://media.test/authorized.mp4")));
            QTRY_VERIFY(!chat.chatState().value("busy").toBool());
            QVERIFY(music.executed.isEmpty());
            QCOMPARE(video.executed.size(), injectThroughTool ? 2 : 1);
            for (const auto &request : video.executed) QCOMPARE(request.command, "video.status");
            QVERIFY(QJsonDocument(network.requests.last()).toJson().contains("VIDEO_SOURCE_NOT_AUTHORIZED"));
            const QString reply = chat.history().last().toObject().value("reply").toString();
            QVERIFY(reply.contains(QStringLiteral("未成功")));
            QVERIFY(!reply.contains(QStringLiteral("操作已确认")));
        }
    }

    void previousTurnVideoSourceDoesNotAuthorizeThisTurn()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {answer(QStringLiteral("好呀")),
            tool("music_video_play", "{\"source\":\"https://media.test/old.mp4\"}"), answer("已播放～")};
        FakeVideoExecutor video;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setVideoExecutor(&video);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true, {}, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(QStringLiteral("聊聊这个视频 https://media.test/old.mp4")));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(video.executed.isEmpty());
        QVERIFY(chat.sendMessage(QStringLiteral("播放这个MV")));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QCOMPARE(video.executed.size(), 1);
        QCOMPARE(video.executed.first().command, "video.status");
        QVERIFY(QJsonDocument(network.requests.at(1)).toJson().contains("https://media.test/old.mp4"));
        QVERIFY(!QJsonDocument(network.requests.at(1).value("tools").toArray()).toJson().contains("music_video_play"));
        QVERIFY(QJsonDocument(network.requests.last()).toJson().contains("VIDEO_SOURCE_NOT_AUTHORIZED"));
    }

    void videoTitleWithoutSourceAsksInsteadOfSearchingMusic()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {answer(QStringLiteral("正在播放《山海》的MV～"))};
        FakeExecutor music;
        FakeVideoExecutor video;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&music);
        commands.setVideoExecutor(&video);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true, {}, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(QStringLiteral("播放《山海》的MV")));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(music.executed.isEmpty());
        QVERIFY(video.executed.isEmpty());
        QCOMPARE(network.requests.size(), 1);
        const QString reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains(QStringLiteral("视频地址或本地文件路径")));
        QVERIFY(!reply.contains(QStringLiteral("正在播放")));
    }

    void negativeQuotedAndChatVideoRequestsCannotWrite()
    {
        for (const auto &user : {QStringLiteral("不要播放视频 https://media.test/clip.mp4"),
                                QStringLiteral("她说“播放视频 https://media.test/clip.mp4”"),
                                QStringLiteral("聊聊这个视频 https://media.test/clip.mp4")}) {
            QTemporaryDir directory;
            FakeNetwork network;
            network.replies = {tool("music_video_play", "{\"source\":\"https://media.test/clip.mp4\"}"), answer("好呀")};
            FakeExecutor music;
            FakeVideoExecutor video;
            MusicCommandRuntime commands([] { return QJsonObject{}; });
            commands.setExecutor(&music);
            commands.setVideoExecutor(&video);
            AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true, {}, nullptr, config(), &network);
            QVERIFY(chat.sendMessage(user));
            QTRY_VERIFY(!chat.chatState().value("busy").toBool());
            QVERIFY(music.executed.isEmpty());
            QCOMPARE(video.executed.size(), 1);
            QCOMPARE(video.executed.first().command, "video.status");
            QVERIFY(QJsonDocument(network.requests.last()).toJson().contains("USER_INTENT_REQUIRED"));
        }
    }

    void heartbeatCannotOpenVideoDialog()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_video_open")};
        FakeVideoExecutor video;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setVideoExecutor(&video);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true, {}, nullptr, config(), &network);
        QVERIFY(chat.sendIdleHeartbeat());
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(video.executed.isEmpty());
        QVERIFY(!network.requests.first().contains("tools"));
    }

    void failedOrStaleVideoReceiptsCannotBecomeSuccess_data()
    {
        QTest::addColumn<QString>("failure");
        for (const char *failure : {"unavailable", "playback", "revision", "session", "state"})
            QTest::newRow(failure) << QString::fromLatin1(failure);
    }
    void failedOrStaleVideoReceiptsCannotBecomeSuccess()
    {
        QFETCH(QString, failure);
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_video_play", "{\"source\":\"https://media.test/clip.mp4\"}"), answer("视频已经播放成功～")};
        FakeExecutor music;
        FakeVideoExecutor video;
        video.available = failure != "unavailable";
        if (failure == "playback") { video.writeOutcome = "failed"; video.writeCode = "VIDEO_PLAYBACK_FAILED"; }
        video.changeRevisionAtVerification = failure == "revision";
        video.changeSessionAtVerification = failure == "session";
        video.failAtVerification = failure == "state";
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&music);
        commands.setVideoExecutor(&video);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true, {}, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(QStringLiteral("播放这个视频 https://media.test/clip.mp4")));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(music.executed.isEmpty());
        QCOMPARE(video.executed.size(), 2);
        QCOMPARE(video.executed.last().command, "video.status");
        const QString reply = chat.history().last().toObject().value("reply").toString();
        QVERIFY(reply.contains(QStringLiteral("视频")));
        QVERIFY(!reply.contains(QStringLiteral("操作已确认")));
        QVERIFY(!reply.contains(QStringLiteral("已经播放成功")));
        if (failure == "unavailable") QVERIFY(reply.contains(QStringLiteral("插件未启用")));
        if (failure == "playback" || failure == "state") QVERIFY(reply.contains(QStringLiteral("播放失败")));
        if (failure == "revision" || failure == "session") QVERIFY(reply.contains(QStringLiteral("无法核实")));
    }

    void musicPlaybackStillUsesMusicRevisionWhenVideoIsAvailable()
    {
        QTemporaryDir directory;
        FakeNetwork network;
        network.replies = {tool("music_play", "{\"trackRef\":\"track-test\"}"), answer("正在播放～")};
        FakeExecutor music;
        FakeVideoExecutor video;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        commands.setExecutor(&music);
        commands.setVideoExecutor(&video);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [&] { return music.revision; }, nullptr, config(), &network);
        QVERIFY(chat.sendMessage(QStringLiteral("播放测试歌曲")));
        QTRY_VERIFY(!chat.chatState().value("busy").toBool());
        QVERIFY(video.executed.isEmpty());
        QCOMPARE(music.executed.size(), 2);
        QCOMPARE(music.executed.first().expectedControlRevision, qint64(7));
        QCOMPARE(music.executed.last().command, "status");
        QVERIFY(chat.history().last().toObject().value("reply").toString().contains(QStringLiteral("正在播放《测试歌曲》")));
        QVERIFY(!QJsonDocument(network.requests.first().value("tools").toArray()).toJson().contains("music_video_play"));
    }

    void liveConfiguredProvider()
    {
        if (!qEnvironmentVariableIsSet("QTMUSIC_ASSISTANT_LIVE_TEST"))
            QSKIP("Explicit opt-in live model smoke test");
        QTemporaryDir directory;
        MusicCommandRuntime commands([] { return QJsonObject{}; });
        FakeExecutor executor;
        commands.setExecutor(&executor);
        AssistantChatRuntime chat(&commands, directory.filePath("chat.sqlite"), true,
                                  [] { return 7; });
        QString error;
        QVERIFY2(chat.sendMessage("你好小汐，今天只想聊天，不放歌。简短打个招呼吧。", &error),
                 qPrintable(error));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 185000);
        const auto last = chat.history().last().toObject();
        QVERIFY2(last.value("state") == "complete", qPrintable(last.value("reply").toString()));
        QVERIFY(executor.executed.isEmpty());
        QVERIFY(chat.sendMessage("现在播放器是什么状态？请调用工具查询真实状态，再简短告诉我。"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 185000);
        QVERIFY2(chat.history().last().toObject().value("state") == "complete",
                 qPrintable(chat.history().last().toObject().value("reply").toString()));
        QVERIFY(!executor.executed.isEmpty());
        QCOMPARE(executor.executed.first().command, "status");
        const auto commandsBeforeHeartbeat = executor.executed.size();
        QVERIFY(chat.sendIdleHeartbeat());
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 185000);
        const auto heartbeat = chat.history().last().toObject();
        QVERIFY2(heartbeat.value("state") == "complete", qPrintable(heartbeat.value("reply").toString()));
        QCOMPARE(heartbeat.value("kind").toString(), "heartbeat");
        QVERIFY(heartbeat.value("user").toString().isEmpty());
        QVERIFY(heartbeat.value("action").toString() != "none");
        QCOMPARE(executor.executed.size(), commandsBeforeHeartbeat);
        qInfo() << "Thinking provider + tool roundtrip + heartbeat action:" << heartbeat.value("action").toString();
    }
};
QTEST_GUILESS_MAIN(AssistantChatTest)
#include "tst_assistantchat.moc"
