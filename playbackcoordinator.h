#ifndef PLAYBACKCOORDINATOR_H
#define PLAYBACKCOORDINATOR_H

#include "mediasourceresolver.h"
#include "media_cache/mediacachetypes.h"
#include "playbackbackend.h"
#include "interface/IPlaybackBoundary.h"
#include <QPointer>
#include "playbackqueue.h"
#include "playbackrecoverycontroller.h"
#include "audio_output/audiooutputtypes.h"

#include <QMetaType>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QString>
#include <QVariant>

enum class PlaybackStatus
{
    Empty,
    Resolving,
    Recovering,
    Opening,
    Buffering,
    Playing,
    Paused,
    Stopped,
    Ended,
    Failed
};

enum class PlaybackMode
{
    Loop,
    Random,
    RepeatOne
};

enum class PlaybackErrorCode
{
    NoCurrentMedia,
    InvalidQueue,
    ResolveFailed,
    OpenFailed,
    PlaybackFailed,
    Cancelled,
    BackendFailure = PlaybackFailed
};

struct PlaybackError
{
    PlaybackErrorCode code = PlaybackErrorCode::PlaybackFailed;
    QString stage;
    quint64 sessionId = 0;
    QString mediaId;
    QString message;
    bool recoverable = true;
};

struct PlaybackSnapshot
{
    quint64 controlRevision = 0;
    PlaybackStatus status = PlaybackStatus::Empty;
    PlaybackMode mode = PlaybackMode::Random;
    PlaybackQueueItem currentItem;
    int currentIndex = -1;
    int queueSize = 0;
    qint64 positionMs = 0;
    qint64 durationMs = 0;
    int bufferedPercent = 0;
    int volume = 20;
    bool muted = false;
    bool hasCurrent = false;
    bool metadataAvailable = false;
    bool seeking = false;
    int recoveryAttempt = 0;
    int recoveryMaxAttempts = 0;
    int nextRetryDelayMs = 0;
    quint64 sessionId = 0;
    QString errorText;
};

struct PlaybackQueueSnapshot
{
    quint64 revision = 0;
    QVector<PlaybackQueueItem> items;
    int currentIndex = -1;
};

Q_DECLARE_METATYPE(PlaybackSnapshot)
Q_DECLARE_METATYPE(PlaybackQueueSnapshot)
Q_DECLARE_METATYPE(PlaybackError)

class MediaCacheGateway;
class NextTrackPrefetcher;
class ILanConnectionService;
struct MediaCacheError;
class QTimer;

class PlaybackCoordinator final : public QObject, public IPlaybackBoundary
{
    Q_OBJECT
    Q_INTERFACES(IPlaybackBoundary)

public:
    explicit PlaybackCoordinator(QObject* parent);
    PlaybackCoordinator(IMediaSourceResolver* resolver,
                        IPlaybackBackend* backend,
                        QObject* parent = nullptr);
    PlaybackCoordinator(
        IMediaSourceResolver* resolver,
        IPlaybackBackend* backend,
        const PlaybackRecoveryPolicy& recoveryPolicy,
        QObject* parent = nullptr);
    ~PlaybackCoordinator() override;

    PlaybackSnapshot snapshot() const;
    bool isPlaybackRequested() const;
    PlaybackQueueSnapshot queueSnapshot() const;
    QVariant metadata(const QString& key) const;
    IPlaybackBackend* playbackBackend() const;

    void replaceQueue(const QVector<PlaybackQueueItem>& items,
                      int currentIndex);
    void clearQueue();
    void restoreQueue(const QVector<PlaybackQueueItem>& items,
                      int currentIndex, qint64 positionMs);

    void play();
    void pause();
    void stop();
    void togglePlayback();
    void previous();
    void next();
    void playIndex(int index);
    bool armEndStop(QObject* owner) override;
    bool endStopArmed(const QObject* owner) const override;
    void cancelEndStop(QObject* owner) override;
    void cyclePlaybackMode();
    void setPlaybackMode(PlaybackMode mode);
    void seekTo(qint64 positionMs);
    void seekRatio(qreal ratio);
    void previewSeekRatio(qreal ratio);
    void setVolume(int volume);
    void setMuted(bool muted);
    void reopenForAudioOutput(quint64 transactionId,
                              const AudioOutputKey& target);
    bool requestMediaExport(quint64 operationId,
                            const PlayableMedia& media,
                            const QString& destinationPath);
    void cancelMediaExport(quint64 operationId);
    void setLanConnectionService(
        ILanConnectionService* service);

signals:
    void controlIntentChanged(quint64 revision);
    void snapshotChanged(const PlaybackSnapshot& snapshot);
    void queueSnapshotChanged(const PlaybackQueueSnapshot& snapshot);
    void currentItemChanged(const PlaybackQueueItem& item);
    void metadataAvailableChanged(bool available);
    void errorOccurred(const PlaybackError& error);
    void analysisMediaChanged(quint64 sessionId,
                              const PlayableMedia& media);
    void analysisSessionInvalidated(quint64 sessionId);
    void audioOutputReopenCompleted(quint64 transactionId,
                                    bool success,
                                    bool cancelled,
                                    const QString& errorText);
    void mediaExportProgress(quint64 operationId, int currentChunk, int totalChunks);
    void mediaExportReady(quint64 operationId, const QString& destinationPath);
    void mediaExportFailed(quint64 operationId, const MediaCacheError& error);

private:
    void noteControlIntent();
    enum class TransportIntent
    {
        Play,
        Pause,
        Stop
    };

    void connectDependencies();
    void beginCurrentResolution(
        TransportIntent intent,
        bool recoveryAttempt = false,
        qint64 adaptiveResumePositionMs = -1);
    PlaybackQueueItem withNetworkHints(const PlaybackQueueItem& item);
    bool automaticPlayback() const;
    void considerAdaptiveBuffering();
    void downgradeForBuffering();
    void selectIndex(int index, TransportIntent intent);
    void invalidateSession();
    void resetMediaState();
    void syncQueueSnapshot();
    void publishSnapshot();
    void publishQueueSnapshot();
    void publishCurrentItem();
    void setMetadataAvailable(bool available);
    int adjacentIndex(int offset) const;
    int randomIndex() const;
    bool acceptsSession(quint64 sessionId) const;
    bool ensureCurrentMedia(const QString& action);
    void reportError(PlaybackErrorCode code,
                     const QString& stage,
                     const QString& message,
                     bool recoverable = true);
    void openResolvedMedia(quint64 sessionId,
                           const PlayableMedia& media);
    void connectCacheGateway();
    void planNextTrackPrefetch();
    bool beginRecovery(
        PlaybackRecoveryFailureCode failureCode,
        PlaybackErrorCode finalErrorCode,
        const QString& stage,
        const QString& message,
        bool recoverable);
    void cancelRecovery();
    void completeRecovery();
    bool recoveryMatchesCurrentQueue(
        const PlaybackRecoveryTicket& ticket) const;
    void clearRecoveryAttemptState();
    void completeAudioOutputReopen();
    void failAudioOutputReopen(const QString& errorText,
                               bool cancelled = false);
    void cancelAudioOutputReopen(const QString& reason);
    bool audioOutputReopenMatchesCurrentQueue() const;

private slots:
    void onMediaResolved(quint64 sessionId,
                         const PlayableMedia& media);
    void onMediaResolveFailed(
        quint64 sessionId,
        const MediaResolveError& error);
    void onCacheLeaseReady(
        quint64 sessionId,
        const PlayableMedia& media);
    void onCacheLeaseBypassed(
        quint64 sessionId,
        const PlayableMedia& media);
    void onOfflineLeaseUnavailable(
        quint64 sessionId,
        const MediaCacheError& error);
    void onBackendStateChanged(
        quint64 sessionId,
        PlaybackBackendState state);
    void onBackendDurationChanged(quint64 sessionId,
                                  qint64 durationMs);
    void onBackendPositionChanged(quint64 sessionId,
                                  qint64 positionMs);
    void onBackendBufferingChanged(quint64 sessionId,
                                   int percent);
    void onBackendMediaEnded(quint64 sessionId);
    void onBackendError(
        quint64 sessionId,
        const PlaybackBackendError& error);
    void onRecoveryRetryReady(
        const PlaybackRecoveryTicket& ticket);
    void onRecoveryChanged(
        const PlaybackRecoverySnapshot& snapshot);
    void onRecoveryExhausted(
        const PlaybackRecoveryTicket& ticket);

private:
    IMediaSourceResolver* m_resolver;
    IPlaybackBackend* m_backend;
    PlaybackRecoveryController* m_recoveryController;
    MediaCacheGateway* m_cacheGateway = nullptr;
    NextTrackPrefetcher* m_prefetcher = nullptr;
    PlaybackQueue m_queue;
    QPointer<QObject> m_endStopOwner;
    PlaybackSnapshot m_snapshot;
    PlayableMedia m_activeMedia;
    quint64 m_sessionId = 0;
    quint64 m_queueRevision = 0;
    TransportIntent m_transportIntent = TransportIntent::Stop;
    bool m_activeMediaValid = false;
    bool m_backendOpening = false;
    bool m_resolutionPending = false;
    bool m_snapshotPublishingSuspended = false;
    int m_plannedNextIndex = -1;
    PlaybackRecoveryTicket m_activeRecoveryTicket;
    PlaybackError m_recoveryFinalError;
    quint64 m_recoveryAttemptSessionId = 0;
    bool m_recoverySeekPending = false;
    bool m_recoveryAwaitingPosition = false;
    bool m_audioOutputReopenActive = false;
    bool m_audioOutputSeekPending = false;
    bool m_audioOutputAwaitingPosition = false;
    quint64 m_audioOutputTransactionId = 0;
    quint64 m_audioOutputQueueRevision = 0;
    quint64 m_audioOutputSessionId = 0;
    QString m_audioOutputMediaId;
    qint64 m_audioOutputResumePositionMs = 0;
    TransportIntent m_audioOutputRestoreIntent =
        TransportIntent::Stop;
    AudioOutputKey m_audioOutputTarget;
    quint64 m_audioOutputIntentTransactionId = 0;
    TransportIntent m_audioOutputTransactionRestoreIntent =
        TransportIntent::Stop;
    struct NetworkState
    {
        int throughputKbps = 0;
        QString currentProfile;
        int rebufferCount = 0;
        qint64 stableMs = 0;
        QElapsedTimer sampleAge;
    };
    QHash<QString, NetworkState> m_networkStates;
    QTimer* m_adaptiveBufferTimer = nullptr;
    qint64 m_adaptiveResumePositionMs = -1;
    qint64 m_adaptiveSeekTargetMs = 0;
    QElapsedTimer m_adaptiveSeekGuard;
    bool m_adaptiveHasPlayed = false;
    qint64 m_restoredPositionMs = -1;
};

#endif // PLAYBACKCOORDINATOR_H
