#include "music_commands/musiccommandruntime.h"
#include "music_commands/musiccommandclient.h"
#include "interface/IAsyncPluginMusicTools.h"
#include "interface/IPluginMusicTools.h"
#include <QTest>
#include <QSignalSpy>
#include <QPointer>

class DomainExecutor : public MusicCommandExecutor {
public:
    qint64 revision = 0;
    QList<MusicCommandRequest> calls;
    bool hold = false;
    QString contextKey() const override { return "fixture"; }
    qint64 controlRevision() const override { return revision; }
    void execute(QObject*, QObject*, const MusicCommandRequest& request, Completion done) override {
        calls.append(request);
        if (!hold) done("succeeded", "OK", {{"state", "playing"}});
    }
    void invalidate() { emit contextInvalidated(); }
};

class DeferredTools : public QObject, public IPluginMusicTools, public IAsyncPluginMusicTools {
    Q_OBJECT
    Q_INTERFACES(IPluginMusicTools IAsyncPluginMusicTools)
public:
    Completion complete;
    QPointer<QObject> active;
    QByteArray manifest;
    QByteArray toolReadme() const override {
        if (!manifest.isEmpty()) return manifest;
        return R"(```qtmusic-tools
[{"name":"plugin.fixture.read","description":"Read","readOnly":true,
  "parameters":{"type":"object","properties":{},"required":[],"additionalProperties":false}}]
```
)";
    }
    QJsonObject invokeTool(const QString&, const QJsonObject&, QString*) override {
        return {{"unexpected", true}};
    }
    void invokeToolAsync(QObject* operation, const QString&, const QJsonObject&, Completion done) override {
        active = operation;
        complete = std::move(done);
    }
};

class MusicCommandRuntimeTest : public QObject {
    Q_OBJECT
    static MusicCommandRequest request(const QString& id = "r1", const QString& command = "status") {
        MusicCommandRequest r; r.requestId = id; r.turnId = "turn"; r.command = command; return r;
    }
private slots:
    void typedRulesAreValidatedBeforePublication()
    {
        DeferredTools fixture;
        MusicCommandRuntime runtime([] { return QJsonObject{}; });
        const auto initial = runtime.commandCatalog().size();
        const QByteArray valid = R"rule(```qtmusic-tools
[{"name":"plugin.fixture.start","description":"Demo","readOnly":false,
  "localIntents":true,"localOnly":true,
  "parameters":{"type":"object","properties":{"wait":{"type":"integer"},"action":{"type":"string","enum":["play"]}},
                "required":["wait","action"],"additionalProperties":false},
  "intents":[{"match":"(.+)later","duration":"wait","arguments":{"action":"play"}}]}]
```
)rule";
        const auto publish = [&](QByteArray data) {
            runtime.setPluginTools("fixture", nullptr);
            fixture.manifest = data;
            runtime.setPluginTools("fixture", &fixture);
            return runtime.commandCatalog().size();
        };
        QCOMPARE(publish(valid), initial + 1);
        for (auto bad : QList<QByteArray>{
                 QByteArray(valid).replace("(.+)later","later"),
                 QByteArray(valid).replace(":\"wait\"",":\"missing\""),
                 QByteArray(valid).replace(":\"play\"",":\"pause\""),
                 QByteArray(valid).replace("\"duration\"","\"text\""),
                 QByteArray(valid).replace("\"action\":\"play\"","\"wait\":42,\"action\":\"play\""),
                 QByteArray(valid).replace("\"arguments\":{\"action\":\"play\"}","\"clock\":\"action\""),
                 QByteArray(valid).replace("\"localIntents\":true","\"localIntents\":true,\"localPrefix\":\"(\"")})
            QCOMPARE(publish(bad), initial);
        QCOMPARE(publish(valid), initial + 1);
    }
    void asyncPluginCompletionIsScopedToProviderAndOwner() {
        MusicCommandRuntime runtime([] { return QJsonObject{}; });
        QObject owner;
        DeferredTools first;
        auto second = std::make_unique<DeferredTools>();
        runtime.setPluginTools("fixture", &first);
        QVERIFY(runtime.submit(&owner, request("old", "plugin.fixture.read")));
        QTRY_VERIFY(first.active);
        runtime.setPluginTools("fixture", second.get());
        QVERIFY(!first.active);
        first.complete({{"stale", true}}, {});
        auto events = runtime.readFeedback(&owner, 0).events;
        QCOMPARE(events.size(), 2);
        QCOMPARE(events.last().code, "PLUGIN_TOOL_UNAVAILABLE");
        QVERIFY(runtime.submit(&owner, request("new", "plugin.fixture.read")));
        QTRY_VERIFY(second->active);
        auto late = second->complete;
        second.reset();
        late({}, {});
        QCOMPARE(runtime.readFeedback(&owner, 0).events.size(), 4);
        QCOMPARE(runtime.readFeedback(&owner, 0).events.last().code, "PLUGIN_TOOL_UNAVAILABLE");
        runtime.setPluginTools("fixture", &first);
        QVERIFY(runtime.submit(&owner, request("twice", "plugin.fixture.read")));
        QTRY_VERIFY(first.active);
        first.complete({{"answer", 42}}, {});
        first.complete({}, "LATE");
        events = runtime.readFeedback(&owner, 0).events;
        QCOMPARE(events.size(), 6);
        QCOMPARE(events.last().data.value("answer").toInt(), 42);
        QTRY_VERIFY(!first.active);
        QVERIFY(runtime.submit(&owner, request("gone", "plugin.fixture.read")));
        QTRY_VERIFY(first.active);
        runtime.closeOwner(&owner);
        QVERIFY(!first.active);
        first.complete({}, {});
        QVERIFY(runtime.readFeedback(&owner, 0).events.isEmpty());
    }
    void independentVideoRoutingAndRevisions() {
        DomainExecutor music, video;
        music.revision = 90; video.revision = 3;
        MusicCommandRuntime runtime([] { return QJsonObject{}; });
        runtime.setExecutor(&music);
        runtime.setVideoExecutor(&video);
        QObject owner;
        auto playVideo = request("video", "video.play");
        playVideo.arguments = {{"source", "https://example.test/mv.mp4"}};
        QVERIFY(runtime.submit(&owner, playVideo));
        QVERIFY(runtime.submit(&owner, request("music", "pause")));
        QTRY_COMPARE(runtime.readFeedback(&owner, 0).events.size(), 4);
        QCOMPARE(video.calls.size(), 1);
        QCOMPARE(video.calls.first().command, QString("video.play"));
        QCOMPARE(video.calls.first().expectedControlRevision, qint64(3));
        QCOMPARE(music.calls.size(), 1);
        QCOMPARE(music.calls.first().command, QString("pause"));
        QCOMPARE(music.calls.first().expectedControlRevision, qint64(90));
    }
    void replacingVideoExecutorDoesNotCancelMusic() {
        DomainExecutor music, video, replacement;
        music.hold = video.hold = true;
        MusicCommandRuntime runtime([] { return QJsonObject{}; });
        runtime.setExecutor(&music); runtime.setVideoExecutor(&video);
        QObject owner;
        QVERIFY(runtime.submit(&owner, request("music", "pause")));
        QVERIFY(runtime.submit(&owner, request("video", "video.pause")));
        QTRY_COMPARE(video.calls.size(), 1);
        QCOMPARE(music.calls.size(), 1);
        runtime.setVideoExecutor(&replacement);
        auto events = runtime.readFeedback(&owner, 0).events;
        QCOMPARE(events.size(), 3);
        QCOMPARE(events.last().requestId, QString("video"));
        QCOMPARE(events.last().outcome, QString("cancelled"));
        music.invalidate();
        events = runtime.readFeedback(&owner, 0).events;
        QCOMPARE(events.size(), 4);
        QCOMPARE(events.last().requestId, QString("music"));
    }
    void unavailableVideoIsNotMusicFallback() {
        int musicReads = 0;
        MusicCommandRuntime runtime([&] { ++musicReads; return QJsonObject{}; });
        QObject owner;
        QVERIFY(runtime.submit(&owner, request("video", "video.status")));
        QTRY_COMPARE(runtime.readFeedback(&owner, 0).events.size(), 2);
        QCOMPARE(runtime.readFeedback(&owner, 0).events.last().code, QString("VIDEO_UNAVAILABLE"));
        QCOMPARE(musicReads, 0);
    }
    void asynchronousResultAndDedup() {
        int calls = 0;
        MusicCommandRuntime runtime([&] { ++calls; return QJsonObject{{"state","paused"},{"sourceUrl","secret"},{"title","<b>song</b>"}}; });
        QObject owner;
        QVERIFY(runtime.submit(&owner, request()));
        QCOMPARE(runtime.readFeedback(&owner, 0).events.size(), 1);
        QTRY_COMPARE(runtime.readFeedback(&owner, 0).events.size(), 2);
        auto page = runtime.readFeedback(&owner, 0);
        QCOMPARE(page.events.last().phase, QStringLiteral("completed"));
        QCOMPARE(page.events.last().data.value("state").toString(), QStringLiteral("paused"));
        QVERIFY(!page.events.last().data.contains("sourceUrl"));
        QCOMPARE(page.events.last().data.value("title").toString(), QStringLiteral("<b>song</b>"));
        QVERIFY(runtime.submit(&owner, request()));
        QCoreApplication::processEvents();
        QCOMPARE(calls, 1);
        QCOMPARE(runtime.readFeedback(&owner, page.nextSequence).events.size(), 0);
        QString error;
        QVERIFY(!runtime.submit(&owner, request("r1","help"), &error));
        QCOMPARE(error, QStringLiteral("REQUEST_ID_CONFLICT"));
    }
    void unknownCommandAndArgumentsAreResults() {
        MusicCommandRuntime runtime([] {return QJsonObject{};});
        QObject owner;
        QVERIFY(runtime.submit(&owner, request("unknown","delete")));
        auto extra = request("extra"); extra.arguments.insert("path", "C:/private");
        QVERIFY(runtime.submit(&owner, extra));
        QTRY_COMPARE(runtime.readFeedback(&owner, 0).events.size(), 4);
        const auto events = runtime.readFeedback(&owner, 0).events;
        QCOMPARE(events[2].code, QStringLiteral("UNKNOWN_COMMAND"));
        QCOMPARE(events[3].code, QStringLiteral("INVALID_ARGUMENTS"));
    }
    void cancellationAndOwnerIsolation() {
        int calls=0;
        MusicCommandRuntime runtime([&] {++calls; return QJsonObject{};});
        QObject first, second;
        QVERIFY(runtime.submit(&first, request()));
        QVERIFY(runtime.submit(&second, request()));
        runtime.cancelOwner(&first);
        QCOMPARE(runtime.readFeedback(&first, 0).events.last().outcome, QStringLiteral("cancelled"));
        QTRY_COMPARE(runtime.readFeedback(&second, 0).events.size(), 2);
        QCOMPARE(calls, 1);
        QCOMPARE(runtime.readFeedback(&first, 0).events.size(), 2);
        runtime.closeOwner(&first);
        QVERIFY(!runtime.submit(&first, request("new")));
        QVERIFY(runtime.readFeedback(&first, 0).events.isEmpty());
    }
    void closeClearsQueuedCallbackBeforeUnload() {
        MusicCommandRuntime runtime([] {return QJsonObject{};});
        QObject owner;
        int callbacks=0;
        runtime.observeFeedback(&owner,[&] { ++callbacks; });
        QVERIFY(runtime.submit(&owner, request()));
        runtime.closeOwner(&owner);
        QCoreApplication::processEvents();
        QCOMPARE(callbacks,0);
        auto* doomed = new QObject;
        QVERIFY(runtime.submit(doomed,request()));
        delete doomed;
        QCoreApplication::processEvents();
    }
    void capacityAndCursorGap() {
        MusicCommandRuntime runtime([] {return QJsonObject{};});
        QObject owner;
        for(int i=0;i<16;++i) QVERIFY(runtime.submit(&owner,request(QString::number(i))));
        QString error;
        QVERIFY(!runtime.submit(&owner,request("overflow"),&error));
        QCOMPARE(error,QStringLiteral("QUEUE_FULL"));
        QCoreApplication::processEvents();
        for(int i=16;i<530;++i) {
            QVERIFY(runtime.submit(&owner,request(QString::number(i))));
            QCoreApplication::processEvents();
        }
        const auto page = runtime.readFeedback(&owner,0);
        QVERIFY(page.gap);
        QCOMPARE(page.events.size(),100);
        QVERIFY(page.events.first().sequence > 1);
        // Completed request identity survives journal eviction.
        QVERIFY(runtime.submit(&owner,request("0")));
        const auto lastPage = runtime.readFeedback(&owner,1060);
        QVERIFY(lastPage.events.isEmpty());
    }
    void readerCanCancelReentrantly() {
        QObject owner;
        MusicCommandRuntime* pointer=nullptr;
        MusicCommandRuntime runtime([&] { pointer->cancelOwner(&owner); return QJsonObject{{"state","playing"}}; });
        pointer=&runtime;
        QVERIFY(runtime.submit(&owner,request()));
        QTRY_COMPARE(runtime.readFeedback(&owner,0).events.size(),2);
        QCOMPARE(runtime.readFeedback(&owner,0).events.last().outcome,QStringLiteral("cancelled"));
    }
    void clientOwnsPendingBeforeQueuedExecution() {
        MusicCommandRuntime runtime([] {return QJsonObject{{"state","stopped"}};});
        MusicCommandClient client(&runtime);
        QSignalSpy events(&client,&MusicCommandClient::feedback);
        QVERIFY(client.submitText("/status"));
        QCOMPARE(client.pendingOperationCount(),1);
        client.cancel();
        QCOMPARE(client.pendingOperationCount(),0);
        QCOMPARE(events.size(),2);
        QCOMPARE(events.last().first().value<MusicCommandEvent>().outcome,QStringLiteral("cancelled"));
        QCoreApplication::processEvents();
        QCOMPARE(events.size(),2);
        client.close();
        QVERIFY(!client.available());
        QVERIFY(!client.submitText("/help"));
    }
    void clientToleratesProviderDestruction() {
        auto* runtime = new MusicCommandRuntime([] {return QJsonObject{};});
        MusicCommandClient client(runtime);
        QVERIFY(client.submitText("/help"));
        delete runtime;
        QVERIFY(!client.available());
        QVERIFY(!client.submitText("/status"));
        client.close();
    }
};
QTEST_GUILESS_MAIN(MusicCommandRuntimeTest)
#include "tst_musiccommandruntime.moc"
