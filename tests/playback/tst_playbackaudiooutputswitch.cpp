#include "playbackcoordinator.h"

#include <QSignalSpy>
#include <QtTest>

class FakeResolver final : public IMediaSourceResolver
{
    Q_OBJECT

public:
    explicit FakeResolver(QObject* parent = nullptr)
        : IMediaSourceResolver(parent)
    {
    }

    void resolve(quint64 sessionId,
                 const PlaybackQueueItem& item) override
    {
        lastSessionId = sessionId;
        lastItem = item;
        if (deferred)
        {
            return;
        }
        resolveNow();
    }

    void cancelBefore(quint64 sessionId) override
    {
        cancelledBefore = sessionId;
    }

    void resolveNow()
    {
        PlayableMedia media;
        media.mediaId = lastItem.musicId;
        media.sourceKind = MediaSourceKind::Local;
        if (lastItem.url.scheme() == QStringLiteral("https")) media.sourceKind = MediaSourceKind::Http;
        media.playbackUrl = lastItem.url;
        media.title = lastItem.title;
        if (lastItem.requestedQualityProfile == QStringLiteral("auto"))
            media.qualityProfile = lastItem.networkHints.rebufferCount > 0
                || lastItem.networkHints.currentProfile == QStringLiteral("speech-saver")
                ? QStringLiteral("speech-saver") : QStringLiteral("data-saver");
        emit mediaResolved(lastSessionId, media);
    }

    PlaybackQueueItem lastItem;
    quint64 lastSessionId = 0;
    quint64 cancelledBefore = 0;
    bool deferred = false;
};

class FakePlaybackBackend final : public IPlaybackBackend
{
    Q_OBJECT

public:
    explicit FakePlaybackBackend(QObject* parent = nullptr)
        : IPlaybackBackend(parent)
    {
    }

    bool open(quint64 sessionId,
              const PlayableMedia&) override
    {
        activeSessionId = sessionId;
        ++openCount;
        emit stateChanged(sessionId, PlaybackBackendState::Stopped);
        return openSucceeds;
    }

    void play() override
    {
        ++playCount;
        emit stateChanged(activeSessionId,
                          PlaybackBackendState::Playing);
    }

    void pause() override
    {
        ++pauseCount;
        emit stateChanged(activeSessionId,
                          PlaybackBackendState::Paused);
    }

    void stop() override
    {
        ++stopCount;
        emit stateChanged(activeSessionId,
                          PlaybackBackendState::Stopped);
    }

    void seek(qint64 positionMs) override
    {
        lastSeekMs = positionMs;
        ++seekCount;
        if (!deferSeekPosition) emit positionChanged(activeSessionId, positionMs);
    }

    void setVolume(int volume) override
    {
        lastVolume = volume;
    }

    void setMuted(bool muted) override
    {
        lastMuted = muted;
    }

    void publishPosition(qint64 positionMs)
    {
        emit positionChanged(activeSessionId, positionMs);
    }

    void finishTrack()
    {
        emit stateChanged(activeSessionId, PlaybackBackendState::Ended);
        emit mediaEnded(activeSessionId);
    }

    quint64 activeSessionId = 0;
    qint64 lastSeekMs = -1;
    int openCount = 0;
    int playCount = 0;
    int pauseCount = 0;
    int stopCount = 0;
    int seekCount = 0;
    int lastVolume = 0;
    bool lastMuted = false;
    bool openSucceeds = true;
    bool deferSeekPosition = false;
};

class PlaybackAudioOutputSwitchTest : public QObject
{
    Q_OBJECT

private slots:
    void controlRevisionIgnoresPositionTicks();
    void restoresPlayingPosition();
    void restoresPausedIntent();
    void queueReplacementCancelsTransaction();
    void previewsSeekWithoutHammeringBackend();
    void advancesAfterMediaEnds();
    void sleepBoundaryIsOneShotAndBoundToTheOwnerAndSong();
    void sustainedBufferingDowngradesAndResumes();
    void adaptivePreparationRetainsUserIntent_data();
    void adaptivePreparationRetainsUserIntent();
    void manualQualityAndShortBufferingDoNotSwitch();
};

static PlaybackQueueItem adaptiveTrack()
{
    PlaybackQueueItem item;
    item.musicId = QStringLiteral("adaptive");
    item.url = QUrl(QStringLiteral("https://music.test/media/stream/adaptive"));
    item.requestContextId = QStringLiteral("server");
    item.durationMs = 180000;
    return item;
}

void PlaybackAudioOutputSwitchTest::sustainedBufferingDowngradesAndResumes()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    coordinator.replaceQueue({adaptiveTrack()}, 0);
    QCOMPARE(resolver.lastItem.requestedQualityProfile, QStringLiteral("auto"));
    backend.publishPosition(15000);
    const auto firstSession = backend.activeSessionId;
    backend.deferSeekPosition = true;
    emit backend.stateChanged(firstSession, PlaybackBackendState::Buffering);
    QTRY_VERIFY_WITH_TIMEOUT(backend.activeSessionId != firstSession, 3500);
    QCOMPARE(resolver.lastItem.networkHints.currentProfile, QStringLiteral("data-saver"));
    QCOMPARE(resolver.lastItem.networkHints.rebufferCount, 1);
    QCOMPARE(backend.lastSeekMs, 15000);
    QCOMPARE(coordinator.snapshot().positionMs, 15000);
    emit backend.positionChanged(firstSession, 0);
    QCOMPARE(coordinator.snapshot().positionMs, 15000);
    backend.publishPosition(0);
    QCOMPARE(coordinator.snapshot().positionMs, 15000);
    backend.publishPosition(15100);
    QCOMPARE(coordinator.snapshot().positionMs, 15100);
    // The lowest rendition cannot cause an endless sequence of reopen attempts.
    const auto lowSession = backend.activeSessionId;
    emit backend.stateChanged(lowSession, PlaybackBackendState::Buffering);
    QTest::qWait(2200);
    QCOMPARE(backend.activeSessionId, lowSession);
}

void PlaybackAudioOutputSwitchTest::adaptivePreparationRetainsUserIntent_data()
{
    QTest::addColumn<QString>("intent");
    QTest::newRow("pause-and-resume") << QStringLiteral("pause");
    QTest::newRow("stop-cancels-late-result") << QStringLiteral("stop");
    QTest::newRow("seek-during-preparation") << QStringLiteral("seek");
}

void PlaybackAudioOutputSwitchTest::adaptivePreparationRetainsUserIntent()
{
    QFETCH(QString, intent);
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    coordinator.replaceQueue({adaptiveTrack()}, 0);
    backend.publishPosition(15000);
    const auto first = backend.activeSessionId;
    resolver.deferred = true;
    emit backend.stateChanged(first, PlaybackBackendState::Buffering);
    QTRY_VERIFY_WITH_TIMEOUT(resolver.lastSessionId != first, 3500);
    if (intent == QStringLiteral("pause")) coordinator.pause();
    if (intent == QStringLiteral("stop")) coordinator.stop();
    if (intent == QStringLiteral("seek")) coordinator.seekTo(30000);
    resolver.resolveNow();
    if (intent == QStringLiteral("stop")) {
        QCOMPARE(backend.openCount, 1);
        QCOMPARE(coordinator.snapshot().status, PlaybackStatus::Stopped);
    } else if (intent == QStringLiteral("pause")) {
        QCOMPARE(coordinator.snapshot().status, PlaybackStatus::Paused);
        QCOMPARE(backend.playCount, 1);
        coordinator.play();
        QCOMPARE(backend.lastSeekMs, 15000);
    } else {
        QCOMPARE(backend.lastSeekMs, 30000);
        QCOMPARE(coordinator.snapshot().positionMs, 30000);
    }
}

void PlaybackAudioOutputSwitchTest::manualQualityAndShortBufferingDoNotSwitch()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    auto item = adaptiveTrack();
    item.requestedQualityProfile = QStringLiteral("original");
    coordinator.replaceQueue({item}, 0);
    const auto original = backend.activeSessionId;
    emit backend.stateChanged(original, PlaybackBackendState::Buffering);
    QTest::qWait(2200);
    QCOMPARE(backend.activeSessionId, original);
    coordinator.replaceQueue({adaptiveTrack()}, 0);
    const auto automatic = backend.activeSessionId;
    emit backend.stateChanged(automatic, PlaybackBackendState::Buffering);
    QTest::qWait(100);
    emit backend.stateChanged(automatic, PlaybackBackendState::Playing);
    QTest::qWait(2200);
    QCOMPARE(backend.activeSessionId, automatic);
}

void PlaybackAudioOutputSwitchTest::controlRevisionIgnoresPositionTicks()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    PlaybackQueueItem track; track.musicId="revision-test";
    track.url=QUrl::fromLocalFile("C:/music/revision-test.wav");
    coordinator.replaceQueue({track},0);
    const auto playing=coordinator.snapshot().controlRevision;
    QVERIFY(playing>0);
    backend.publishPosition(1000);
    backend.publishPosition(2000);
    QCOMPARE(coordinator.snapshot().controlRevision,playing);
    coordinator.pause();
    QVERIFY(coordinator.snapshot().controlRevision>playing);
    const auto paused=coordinator.snapshot().controlRevision;
    coordinator.play();
    QVERIFY(coordinator.snapshot().controlRevision>paused);
}

namespace
{
PlaybackQueueItem queueItem(const QString& id)
{
    PlaybackQueueItem item;
    item.musicId = id;
    item.title = id;
    item.url = QUrl::fromLocalFile(
        QStringLiteral("C:/music/%1.mp3").arg(id));
    return item;
}

AudioOutputKey targetOutput()
{
    return AudioOutputKey{
        QStringLiteral("mmdevice"),
        QStringLiteral("headset"),
        false
    };
}
}

void PlaybackAudioOutputSwitchTest::restoresPlayingPosition()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    coordinator.replaceQueue({queueItem(QStringLiteral("track-1"))}, 0);
    backend.publishPosition(42000);
    QSignalSpy completed(
        &coordinator,
        &PlaybackCoordinator::audioOutputReopenCompleted);

    coordinator.reopenForAudioOutput(7, targetOutput());

    QCOMPARE(completed.count(), 1);
    const QList<QVariant> result = completed.takeFirst();
    QCOMPARE(result.at(0).toULongLong(), quint64(7));
    QVERIFY(result.at(1).toBool());
    QVERIFY(!result.at(2).toBool());
    QCOMPARE(backend.lastSeekMs, qint64(42000));
    QCOMPARE(coordinator.snapshot().status,
             PlaybackStatus::Playing);
}

void PlaybackAudioOutputSwitchTest::restoresPausedIntent()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    coordinator.replaceQueue({queueItem(QStringLiteral("track-2"))}, 0);
    backend.publishPosition(18000);
    coordinator.pause();
    const int pauseCountBeforeSwitch = backend.pauseCount;

    coordinator.reopenForAudioOutput(8, targetOutput());

    QCOMPARE(backend.lastSeekMs, qint64(18000));
    QCOMPARE(backend.pauseCount, pauseCountBeforeSwitch + 1);
    QCOMPARE(coordinator.snapshot().status,
             PlaybackStatus::Paused);
}

void PlaybackAudioOutputSwitchTest::queueReplacementCancelsTransaction()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    coordinator.replaceQueue({queueItem(QStringLiteral("track-3"))}, 0);
    resolver.deferred = true;
    QSignalSpy completed(
        &coordinator,
        &PlaybackCoordinator::audioOutputReopenCompleted);

    coordinator.reopenForAudioOutput(9, targetOutput());
    coordinator.replaceQueue({queueItem(QStringLiteral("track-4"))}, 0);

    QCOMPARE(completed.count(), 1);
    const QList<QVariant> result = completed.takeFirst();
    QVERIFY(!result.at(1).toBool());
    QVERIFY(result.at(2).toBool());
}

void PlaybackAudioOutputSwitchTest::previewsSeekWithoutHammeringBackend()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    PlaybackQueueItem item = queueItem(QStringLiteral("track-preview"));
    item.durationMs = 100000;
    coordinator.replaceQueue({item}, 0);

    coordinator.previewSeekRatio(0.25);
    QCOMPARE(backend.seekCount, 0);
    QCOMPARE(coordinator.snapshot().positionMs, qint64(25000));
    QVERIFY(coordinator.snapshot().seeking);

    backend.publishPosition(1200);
    QCOMPARE(coordinator.snapshot().positionMs, qint64(25000));

    coordinator.seekRatio(0.6);
    QCOMPARE(backend.seekCount, 1);
    QCOMPARE(backend.lastSeekMs, qint64(60000));
    QCOMPARE(coordinator.snapshot().positionMs, qint64(60000));
    QVERIFY(!coordinator.snapshot().seeking);
}

void PlaybackAudioOutputSwitchTest::sleepBoundaryIsOneShotAndBoundToTheOwnerAndSong()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator player(&resolver, &backend);
    QObject timer;
    QVERIFY(!player.armEndStop(&timer));
    player.replaceQueue({queueItem("one"), queueItem("two")}, 0);
    player.setPlaybackMode(PlaybackMode::RepeatOne);
    QVERIFY(player.armEndStop(&timer));
    player.pause();
    player.play();
    backend.finishTrack();
    QCOMPARE(player.snapshot().status, PlaybackStatus::Stopped);
    QCOMPARE(player.snapshot().currentIndex, 0);
    QVERIFY(!player.endStopArmed(&timer));
    player.play();
    player.setPlaybackMode(PlaybackMode::Loop);
    {
        QObject temporary;
        QVERIFY(player.armEndStop(&temporary));
    }
    backend.finishTrack();
    QCOMPARE(player.snapshot().currentIndex, 1);
    QVERIFY(player.armEndStop(&timer));
    player.next();
    QVERIFY(!player.endStopArmed(&timer));
    backend.finishTrack();
    QCOMPARE(player.snapshot().status, PlaybackStatus::Playing);
    QVERIFY(player.armEndStop(&timer));
    player.replaceQueue({queueItem("other")}, 0);
    QVERIFY(!player.endStopArmed(&timer));
}

void PlaybackAudioOutputSwitchTest::advancesAfterMediaEnds()
{
    FakeResolver resolver;
    FakePlaybackBackend backend;
    PlaybackCoordinator coordinator(&resolver, &backend);
    coordinator.replaceQueue({queueItem(QStringLiteral("first")),
                              queueItem(QStringLiteral("second"))}, 0);
    QCOMPARE(coordinator.snapshot().currentIndex, 0);
    QCOMPARE(coordinator.snapshot().status, PlaybackStatus::Playing);

    backend.finishTrack();
    QCOMPARE(coordinator.snapshot().currentIndex, 1);
    QCOMPARE(coordinator.snapshot().status, PlaybackStatus::Playing);
    QCOMPARE(resolver.lastItem.musicId, QStringLiteral("second"));

    backend.finishTrack();
    QCOMPARE(coordinator.snapshot().currentIndex, 0);
    QCOMPARE(coordinator.snapshot().status, PlaybackStatus::Playing);
}

QTEST_MAIN(PlaybackAudioOutputSwitchTest)
#include "tst_playbackaudiooutputswitch.moc"
