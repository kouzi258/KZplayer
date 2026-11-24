#include "music_commands/musiccommandruntime.h"
#include "music_commands/musiccommandclient.h"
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

class MusicCommandRuntimeTest : public QObject {
    Q_OBJECT
    static MusicCommandRequest request(const QString& id = "r1", const QString& command = "status") {
        MusicCommandRequest r; r.requestId = id; r.turnId = "turn"; r.command = command; return r;
    }
private slots:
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
