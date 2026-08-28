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
        media.playbackUrl = lastItem.url;
        media.title = lastItem.title;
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
        emit positionChanged(activeSessionId, positionMs);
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

    quint64 activeSessionId = 0;
    qint64 lastSeekMs = -1;
    int openCount = 0;
    int playCount = 0;
    int pauseCount = 0;
    int stopCount = 0;
    int lastVolume = 0;
    bool lastMuted = false;
    bool openSucceeds = true;
};

class PlaybackAudioOutputSwitchTest : public QObject
{
    Q_OBJECT

private slots:
    void restoresPlayingPosition();
    void restoresPausedIntent();
    void queueReplacementCancelsTransaction();
};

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

QTEST_MAIN(PlaybackAudioOutputSwitchTest)
#include "tst_playbackaudiooutputswitch.moc"
