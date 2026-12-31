#include "music_commands/videocommandexecutor.h"
#include <QJsonDocument>
#include "interface/IMvPlayerService.h"

#include <QPointer>
#include <QTest>

class FakeVideoService final : public QObject, public IMvPlayerService
{
    Q_OBJECT
    Q_INTERFACES(IMvPlayerService)
public:
    qint64 revision = 4;
    QString session = QStringLiteral("initial-video");
    QString state = QStringLiteral("paused");
    bool active = true;
    bool admitted = true;
    bool advanceRevision = true;
    bool initialNotification = false;
    bool fileDialogOpen = false;
    bool openDialog = true;
    QString error;
    int commands = 0;
    QString lastCommand;
    QJsonObject lastArguments;
    std::function<void()> duringCommand;

    QJsonObject videoState() const override
    {
        return {{"state", active ? state : QStringLiteral("unavailable")},
                {"available", active}, {"title", "Example video"},
                {"fileDialogOpen", fileDialogOpen},
                {"positionMs", 1000}, {"durationMs", 6000}, {"seekable", true},
                {"volume", 80}, {"muted", false},
                {"controlRevision", QString::number(revision)}, {"playbackSessionId", session},
                {"source", "https://private.example/video?token=secret"},
                {"path", "C:/private/video.mp4"}, {"errorDetail", "private error"}};
    }

    bool executeVideoCommand(const QString& command, const QJsonObject& arguments,
                             QString* resultError) override
    {
        ++commands;
        lastCommand = command;
        lastArguments = arguments;
        if (advanceRevision) ++revision;
        if (command == "video.play") session = QStringLiteral("video-%1").arg(revision);
        if (command == "video.open" && openDialog) fileDialogOpen = true;
        if (command == "video.play" || command == "video.resume") state = "opening";
        emit videoChanged();
        if (duringCommand) duringCommand();
        if (resultError) *resultError = error;
        return admitted;
    }

    QMetaObject::Connection observeVideo(QObject* context, std::function<void()> callback) override
    {
        const auto connection = connect(this, &FakeVideoService::videoChanged, context,
                                        callback, Qt::DirectConnection);
        if (initialNotification) callback();
        return connection;
    }

    void publish(const QString& nextState)
    {
        state = nextState;
        emit videoChanged();
    }
    int observerCount() const { return receivers(SIGNAL(videoChanged())); }
signals:
    void videoChanged();
};

class VideoCommandExecutorTest final : public QObject
{
    Q_OBJECT
    struct Result
    {
        int calls = 0;
        QString outcome;
        QString code;
        QJsonObject data;
        MusicCommandExecutor::Completion completion()
        {
            return [this](QString resultOutcome, QString resultCode, QJsonObject resultData) {
                ++calls;
                outcome = std::move(resultOutcome);
                code = std::move(resultCode);
                data = std::move(resultData);
            };
        }
    };

    static MusicCommandRequest request(const QString& command, qint64 revision = -1)
    {
        MusicCommandRequest result;
        result.requestId = QStringLiteral("video-request");
        result.turnId = QStringLiteral("video-turn");
        result.command = command;
        result.expectedControlRevision = revision;
        if (command == "video.play") result.arguments.insert("source", "https://example.com/mv.mp4");
        return result;
    }

private slots:
    void boundVideoWaitsForTheCurrentSongAndDoesNotLeakItsSource()
    {
        FakeVideoService service;
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return &service; });
        VideoCommandExecutor::Resolved deliver;
        executor.setBoundResolver([&](QObject*, VideoCommandExecutor::Resolved done) {
            deliver = std::move(done);
        });
        Result result;
        executor.execute(&owner, &operation, request("video.current", 4), result.completion());
        QCOMPARE(service.commands, 0);
        QVERIFY(deliver);
        deliver("https://private.example/mv?token=secret", "山海", {});
        QCOMPARE(service.commands, 1);
        QCOMPARE(service.lastCommand, "video.play");
        QCOMPARE(service.lastArguments.value("title").toString(), "山海");
        QCOMPARE(result.calls, 0);
        service.publish("playing");
        QCOMPARE(result.code, "PLAYING");
        QVERIFY(!QJsonDocument(result.data).toJson().contains("secret"));
        QObject second;
        Result stale;
        executor.execute(&owner, &second, request("video.current", 5), stale.completion());
        ++service.revision;
        deliver("file:///sample.mp4", "", {});
        QCOMPARE(stale.code, "SUPERSEDED");
        QCOMPARE(service.commands, 1);
        QObject missing;
        Result noVideo;
        executor.execute(&owner, &missing, request("video.current", 6), noVideo.completion());
        deliver({}, {}, "NO_BOUND_VIDEO");
        QCOMPARE(noVideo.code, "NO_BOUND_VIDEO");
        QCOMPARE(service.commands, 1);
    }
    void statusProjectsOwnedFieldsAndHasIndependentRevision()
    {
        QObject owner, operation;
        auto* service = new FakeVideoService;
        VideoCommandExecutor executor([&] { return service; });
        QCOMPARE(executor.contextKey(), QStringLiteral("video"));
        QCOMPARE(executor.controlRevision(), 4);
        Result result;
        executor.execute(&owner, &operation, request("video.status", 98765), result.completion());
        QCOMPARE(result.calls, 1);
        QCOMPARE(result.outcome, QStringLiteral("succeeded"));
        QCOMPARE(result.data.size(), 9);
        QCOMPARE(result.data.value("controlRevision").toString(), QStringLiteral("4"));
        QVERIFY(!result.data.contains("source"));
        QVERIFY(!result.data.contains("path"));
        QVERIFY(!result.data.contains("errorDetail"));
        QCOMPARE(service->commands, 0);
        delete service;
        service = nullptr;
        QCOMPARE(result.data.value("title").toString(), QStringLiteral("Example video"));
        QCOMPARE(executor.controlRevision(), -1);
    }

    void playWaitsForActualStateAndCompletesOnce()
    {
        FakeVideoService service;
        QObject owner, operation;
        int shown = 0;
        VideoCommandExecutor executor([&] { return &service; }, [&] { ++shown; });
        Result result;
        executor.execute(&owner, &operation, request("video.play", 4), result.completion());
        QCOMPARE(shown, 1);
        QCOMPARE(service.commands, 1);
        QCOMPARE(service.lastArguments.value("source").toString(), QStringLiteral("https://example.com/mv.mp4"));
        QCOMPARE(result.calls, 0);
        QVERIFY(operation.property("submitted").toBool());
        service.publish("buffering");
        QCOMPARE(result.calls, 0);
        service.publish("playing");
        QCOMPARE(result.calls, 1);
        QCOMPARE(result.code, QStringLiteral("PLAYING"));
        QCOMPARE(result.data.value("playbackSessionId").toString(), QStringLiteral("video-5"));
        QCOMPARE(service.observerCount(), 0);
        service.publish("playing");
        QCOMPARE(result.calls, 1);
    }

    void pauseResumeStopWaitForTheirOwnTarget()
    {
        FakeVideoService service;
        service.state = "playing";
        QObject owner;
        int shown = 0;
        VideoCommandExecutor executor([&] { return &service; }, [&] { ++shown; });
        for (const auto& pair : {qMakePair(QStringLiteral("video.pause"), QStringLiteral("paused")),
                                 qMakePair(QStringLiteral("video.resume"), QStringLiteral("playing")),
                                 qMakePair(QStringLiteral("video.stop"), QStringLiteral("stopped"))}) {
            QObject operation;
            Result result;
            executor.execute(&owner, &operation, request(pair.first, service.revision), result.completion());
            QCOMPARE(result.calls, 0);
            service.publish(pair.second);
            QCOMPARE(result.calls, 1);
            QCOMPARE(result.outcome, QStringLiteral("succeeded"));
        }
        QCOMPARE(shown, 1);
    }

    void asynchronousLoadingFailureIsNotSuccess()
    {
        FakeVideoService service;
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return &service; });
        Result result;
        executor.execute(&owner, &operation, request("video.play"), result.completion());
        service.publish("error");
        QCOMPARE(result.calls, 1);
        QCOMPARE(result.outcome, QStringLiteral("failed"));
        QCOMPARE(result.code, QStringLiteral("VIDEO_PLAYBACK_FAILED"));
        QVERIFY(result.data.value("submitted").toBool());
    }

    void synchronousCallbacksUsePostSubmissionTokens()
    {
        FakeVideoService service;
        service.initialNotification = true;
        service.duringCommand = [&] { service.publish("playing"); };
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return &service; });
        Result result;
        executor.execute(&owner, &operation, request("video.play"), result.completion());
        QCOMPARE(result.calls, 1);
        QCOMPARE(result.code, QStringLiteral("PLAYING"));
        QCOMPARE(result.data.value("controlRevision").toString(), QStringLiteral("5"));
    }

    void nestedUserControlSupersedesSynchronousSubmission()
    {
        FakeVideoService service;
        service.duringCommand = [&] { ++service.revision; service.publish("playing"); };
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return &service; });
        Result result;
        executor.execute(&owner, &operation, request("video.play"), result.completion());
        QCOMPARE(result.calls, 1);
        QCOMPARE(result.outcome, QStringLiteral("superseded"));
        QCOMPARE(result.code, QStringLiteral("SUPERSEDED"));
    }

    void revisionOrSessionChangesSupersede()
    {
        for (const bool changeSession : {false, true}) {
            FakeVideoService service;
            QObject owner, operation;
            VideoCommandExecutor executor([&] { return &service; });
            Result result;
            executor.execute(&owner, &operation, request("video.play"), result.completion());
            if (changeSession) service.session = "another-session";
            else ++service.revision;
            service.publish("playing");
            QCOMPARE(result.calls, 1);
            QCOMPARE(result.code, QStringLiteral("SUPERSEDED"));
        }
    }

    void openAcknowledgesDialogAndDoesNotWaitForSelection()
    {
        FakeVideoService service;
        QObject owner, operation;
        int shown = 0;
        VideoCommandExecutor executor([&] { return &service; }, [&] { ++shown; });
        Result result;
        executor.execute(&owner, &operation, request("video.open"), result.completion());
        QCOMPARE(shown, 1);
        QCOMPARE(result.calls, 1);
        QCOMPARE(result.code, QStringLiteral("DIALOG_OPENED"));
        QCOMPARE(service.lastCommand, QStringLiteral("video.open"));
        QCOMPARE(service.observerCount(), 0);
    }

    void missingWrongAndDisabledProvidersAreUnavailable()
    {
        FakeVideoService service;
        service.active = false;
        QObject wrong;
        for (QObject* provider : {static_cast<QObject*>(nullptr), &wrong, static_cast<QObject*>(&service)}) {
            QObject owner, operation;
            VideoCommandExecutor executor([&] { return provider; });
            Result result;
            executor.execute(&owner, &operation, request("video.status"), result.completion());
            QCOMPARE(result.calls, 1);
            QCOMPARE(result.code, QStringLiteral("VIDEO_UNAVAILABLE"));
            QCOMPARE(executor.controlRevision(), -1);
        }
    }

    void openWithoutDialogIsNotSuccessful()
    {
        FakeVideoService service;
        service.openDialog = false;
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return &service; });
        Result result;
        executor.execute(&owner, &operation, request("video.open"), result.completion());
        QCOMPARE(result.calls, 1);
        QCOMPARE(result.outcome, QStringLiteral("failed"));
        QCOMPARE(result.code, QStringLiteral("VIDEO_COMMAND_FAILED"));
    }

    void providerReplacementAndDisableAreDetected()
    {
        FakeVideoService first, second;
        QObject* provider = &first;
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return provider; });
        Result result;
        executor.execute(&owner, &operation, request("video.play"), result.completion());
        provider = &second;
        QTRY_COMPARE_WITH_TIMEOUT(result.calls, 1, 1000);
        QCOMPARE(result.code, QStringLiteral("VIDEO_UNAVAILABLE"));
        QCOMPARE(second.commands, 0);

        QObject otherOperation;
        Result other;
        executor.execute(&owner, &otherOperation, request("video.play"), other.completion());
        second.active = false;
        second.publish("playing");
        QCOMPARE(other.calls, 1);
        QCOMPARE(other.code, QStringLiteral("VIDEO_UNAVAILABLE"));
    }

    void providerDestructionCompletesWithoutDanglingInterface()
    {
        auto* service = new FakeVideoService;
        QPointer<QObject> provider(service);
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return provider.data(); });
        Result result;
        executor.execute(&owner, &operation, request("video.play"), result.completion());
        delete service;
        QCOMPARE(result.calls, 1);
        QCOMPARE(result.code, QStringLiteral("VIDEO_UNAVAILABLE"));
    }

    void cancellationOnlyStopsObservation()
    {
        FakeVideoService service;
        QObject owner;
        auto* operation = new QObject;
        VideoCommandExecutor executor([&] { return &service; }, {}, 10);
        Result result;
        executor.execute(&owner, operation, request("video.play"), result.completion());
        QCOMPARE(service.observerCount(), 1);
        delete operation;
        QCOMPARE(service.observerCount(), 0);
        service.publish("playing");
        QTest::qWait(30);
        QCOMPARE(result.calls, 0);
        QCOMPARE(service.commands, 1);
        QCOMPARE(service.state, QStringLiteral("playing"));
    }

    void cancellationDuringSynchronousSubmitDoesNotComplete()
    {
        FakeVideoService service;
        QObject owner;
        QPointer<QObject> operation(new QObject);
        service.duringCommand = [&] { delete operation.data(); };
        VideoCommandExecutor executor([&] { return &service; });
        Result result;
        executor.execute(&owner, operation, request("video.play"), result.completion());
        QVERIFY(!operation);
        QCOMPARE(result.calls, 0);
        QCOMPARE(service.observerCount(), 0);
    }

    void destroyingOwnerOrExecutorCancelsObservation()
    {
        FakeVideoService service;
        auto* owner = new QObject;
        QObject firstOperation, secondOperation, secondOwner;
        auto* executor = new VideoCommandExecutor([&] { return &service; }, {}, 10);
        Result first, second;
        executor->execute(owner, &firstOperation, request("video.play"), first.completion());
        delete owner;
        QCOMPARE(service.observerCount(), 0);
        executor->execute(&secondOwner, &secondOperation, request("video.play"), second.completion());
        delete executor;
        QCOMPARE(service.observerCount(), 0);
        service.publish("playing");
        QTest::qWait(30);
        QCOMPARE(first.calls, 0);
        QCOMPARE(second.calls, 0);
        QCOMPARE(service.commands, 2);
    }

    void newerRequestSupersedesOnlyTheOlderObservation()
    {
        FakeVideoService service;
        QObject owner, firstOperation, secondOperation;
        VideoCommandExecutor executor([&] { return &service; });
        Result first, second;
        executor.execute(&owner, &firstOperation, request("video.play"), first.completion());
        executor.execute(&owner, &secondOperation, request("video.play"), second.completion());
        QCOMPARE(first.calls, 1);
        QCOMPARE(first.code, QStringLiteral("SUPERSEDED"));
        QCOMPARE(second.calls, 0);
        service.publish("playing");
        QCOMPARE(first.calls, 1);
        QCOMPARE(second.calls, 1);
        QCOMPARE(second.code, QStringLiteral("PLAYING"));
    }

    void timeoutIsNotPlaybackSuccess()
    {
        FakeVideoService service;
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return &service; }, {}, 10);
        Result result;
        executor.execute(&owner, &operation, request("video.play"), result.completion());
        QTRY_COMPARE_WITH_TIMEOUT(result.calls, 1, 1000);
        QCOMPARE(result.outcome, QStringLiteral("timed_out"));
        QCOMPARE(result.code, QStringLiteral("VIDEO_TIMEOUT"));
        QVERIFY(result.data.value("submitted").toBool());
        service.publish("playing");
        QCOMPARE(result.calls, 1);
    }

    void rejectedCommandErrorCannotLeakSource()
    {
        FakeVideoService service;
        service.admitted = false;
        service.advanceRevision = false;
        service.error = "Cannot read C:/private/video.mp4?token=secret";
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return &service; });
        Result result;
        executor.execute(&owner, &operation, request("video.pause"), result.completion());
        QCOMPARE(result.outcome, QStringLiteral("failed"));
        QCOMPARE(result.code, QStringLiteral("VIDEO_COMMAND_FAILED"));
        QVERIFY(!result.data.value("submitted").toBool());
    }

    void invalidSourcePreservesMachineCode()
    {
        FakeVideoService service;
        service.admitted = false;
        service.advanceRevision = false;
        service.error = "INVALID_VIDEO_SOURCE";
        QObject owner, operation;
        VideoCommandExecutor executor([&] { return &service; });
        Result result;
        executor.execute(&owner, &operation, request("video.play"), result.completion());
        QCOMPARE(result.outcome, QStringLiteral("failed"));
        QCOMPARE(result.code, QStringLiteral("INVALID_VIDEO_SOURCE"));
    }

    void staleRevisionAndMusicCommandsNeverReachVideoService()
    {
        FakeVideoService service;
        QObject owner;
        VideoCommandExecutor executor([&] { return &service; });
        QObject staleOperation;
        Result stale;
        executor.execute(&owner, &staleOperation, request("video.play", 3), stale.completion());
        QCOMPARE(stale.code, QStringLiteral("SUPERSEDED"));
        for (const auto* command : {"play", "pause", "playlist.create", "playlist.add"}) {
            QObject operation;
            Result result;
            executor.execute(&owner, &operation, request(QString::fromLatin1(command)), result.completion());
            QCOMPARE(result.code, QStringLiteral("UNKNOWN_COMMAND"));
        }
        QCOMPARE(service.commands, 0);
    }

    void missingSourceIsRejectedBeforeShowingPlayer()
    {
        FakeVideoService service;
        QObject owner, operation;
        int shown = 0;
        VideoCommandExecutor executor([&] { return &service; }, [&] { ++shown; });
        auto invalid = request("video.play");
        invalid.arguments = {};
        Result result;
        executor.execute(&owner, &operation, invalid, result.completion());
        QCOMPARE(result.code, QStringLiteral("INVALID_ARGUMENTS"));
        QCOMPARE(service.commands, 0);
        QCOMPARE(shown, 0);
    }
};

QTEST_GUILESS_MAIN(VideoCommandExecutorTest)
#include "tst_videocommandexecutor.moc"
