#include "playbackcoordinator.h"

#include "media_cache/mediacachegateway.h"
#include "media_cache/nexttrackprefetcher.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QImage>
#include <QRandomGenerator>
#include <QTimer>
#include <QtGlobal>

namespace
{
PlaybackStatus coordinatorStatus(PlaybackBackendState state,
                                 bool hasCurrent)
{
    if (!hasCurrent)
    {
        return PlaybackStatus::Empty;
    }

    switch (state)
    {
    case PlaybackBackendState::Opening:
        return PlaybackStatus::Opening;
    case PlaybackBackendState::Buffering:
        return PlaybackStatus::Buffering;
    case PlaybackBackendState::Playing:
        return PlaybackStatus::Playing;
    case PlaybackBackendState::Paused:
        return PlaybackStatus::Paused;
    case PlaybackBackendState::Ended:
        return PlaybackStatus::Ended;
    case PlaybackBackendState::Failed:
        return PlaybackStatus::Failed;
    case PlaybackBackendState::Idle:
    case PlaybackBackendState::Stopped:
    default:
        return PlaybackStatus::Stopped;
    }
}

PlaybackRecoveryFailureCode recoveryCode(
    MediaResolveErrorCode code)
{
    switch (code)
    {
    case MediaResolveErrorCode::NetworkFailure:
    case MediaResolveErrorCode::NetworkUnavailable:
    case MediaResolveErrorCode::HttpClientFailure:
        return PlaybackRecoveryFailureCode::Network;
    case MediaResolveErrorCode::ServerFailure:
        return PlaybackRecoveryFailureCode::Server;
    case MediaResolveErrorCode::AuthenticationRequired:
        return PlaybackRecoveryFailureCode::Authentication;
    case MediaResolveErrorCode::Cancelled:
        return PlaybackRecoveryFailureCode::Cancelled;
    case MediaResolveErrorCode::InvalidSource:
    case MediaResolveErrorCode::FileNotFound:
    case MediaResolveErrorCode::UnsupportedSource:
        return PlaybackRecoveryFailureCode::InvalidSource;
    }
    return PlaybackRecoveryFailureCode::Other;
}

PlaybackRecoveryFailureCode recoveryCode(
    MediaCacheErrorCode code)
{
    switch (code)
    {
    case MediaCacheErrorCode::NetworkUnavailable:
    case MediaCacheErrorCode::NetworkFailure:
        return PlaybackRecoveryFailureCode::Network;
    case MediaCacheErrorCode::ServerFailure:
        return PlaybackRecoveryFailureCode::Server;
    case MediaCacheErrorCode::CacheUnavailable:
    case MediaCacheErrorCode::NotInitialized:
    case MediaCacheErrorCode::OriginVersionChanged:
        return PlaybackRecoveryFailureCode::CacheUnavailable;
    case MediaCacheErrorCode::AuthenticationRequired:
        return PlaybackRecoveryFailureCode::Authentication;
    case MediaCacheErrorCode::Cancelled:
        return PlaybackRecoveryFailureCode::Cancelled;
    case MediaCacheErrorCode::InvalidRequest:
    case MediaCacheErrorCode::RangeRejected:
    case MediaCacheErrorCode::InvalidResponse:
        return PlaybackRecoveryFailureCode::Other;
    }
    return PlaybackRecoveryFailureCode::Other;
}

QString recoveryMediaId(const PlaybackQueueItem& item)
{
    if (!item.musicId.isEmpty())
    {
        return item.musicId;
    }
    return QStringLiteral("url_")
           + QString::fromLatin1(
               QCryptographicHash::hash(
                   item.url.toString(QUrl::FullyEncoded)
                       .toUtf8(),
                   QCryptographicHash::Sha256)
                   .toHex());
}
}

PlaybackCoordinator::PlaybackCoordinator(
    IMediaSourceResolver* resolver,
    IPlaybackBackend* backend,
    QObject* parent)
    : PlaybackCoordinator(resolver,
                          backend,
                          PlaybackRecoveryPolicy(),
                          parent)
{
}

PlaybackCoordinator::PlaybackCoordinator(
    IMediaSourceResolver* resolver,
    IPlaybackBackend* backend,
    const PlaybackRecoveryPolicy& recoveryPolicy,
    QObject* parent)
    : QObject(parent)
    , m_resolver(resolver)
    , m_backend(backend)
    , m_recoveryController(
          new PlaybackRecoveryController(recoveryPolicy, this))
{
    Q_ASSERT(m_resolver);
    Q_ASSERT(m_backend);

    qRegisterMetaType<PlayableMedia>();
    qRegisterMetaType<MediaResolveError>();
    qRegisterMetaType<PlaybackBackendState>();
    qRegisterMetaType<PlaybackBackendError>();
    qRegisterMetaType<PlaybackSnapshot>();
    qRegisterMetaType<PlaybackQueueSnapshot>();
    qRegisterMetaType<PlaybackError>();
    qRegisterMetaType<PlaybackRecoveryTicket>();
    qRegisterMetaType<PlaybackRecoverySnapshot>();

    connectDependencies();
    m_adaptiveBufferTimer = new QTimer(this);
    m_adaptiveBufferTimer->setSingleShot(true);
    connect(m_adaptiveBufferTimer, &QTimer::timeout, this, &PlaybackCoordinator::downgradeForBuffering);
    m_backend->setVolume(m_snapshot.volume);
    m_backend->setMuted(m_snapshot.muted);
}

PlaybackCoordinator::~PlaybackCoordinator()
{
    if (m_audioOutputReopenActive)
    {
        m_audioOutputReopenActive = false;
    }
    disconnect(m_recoveryController, nullptr, this, nullptr);
    m_recoveryController->cancel();
    // The prefetcher cancels cache work in its destructor. QObject would
    // otherwise destroy the earlier-created gateway first.
    auto* prefetcher = m_prefetcher;
    m_prefetcher = nullptr;
    delete prefetcher;
    if (m_cacheGateway)
    {
        m_cacheGateway->shutdown();
    }
}

PlaybackSnapshot PlaybackCoordinator::snapshot() const
{
    return m_snapshot;
}
bool PlaybackCoordinator::isPlaybackRequested() const { return m_transportIntent == TransportIntent::Play; }
void PlaybackCoordinator::noteControlIntent()
{
    ++m_snapshot.controlRevision;
    emit controlIntentChanged(m_snapshot.controlRevision);
}

PlaybackQueueSnapshot PlaybackCoordinator::queueSnapshot() const
{
    PlaybackQueueSnapshot snapshot;
    snapshot.revision = m_queueRevision;
    snapshot.items = m_queue.items();
    snapshot.currentIndex = m_queue.currentIndex();
    return snapshot;
}

QVariant PlaybackCoordinator::metadata(const QString& key) const
{
    if (!m_activeMediaValid)
    {
        return {};
    }

    if (key.compare(QStringLiteral("Title"),
                    Qt::CaseInsensitive) == 0)
    {
        return m_activeMedia.title;
    }
    if (key.compare(QStringLiteral("AlbumTitle"),
                    Qt::CaseInsensitive) == 0)
    {
        return m_activeMedia.album;
    }
    if (key.compare(QStringLiteral("ContributingArtist"),
                    Qt::CaseInsensitive) == 0)
    {
        return m_activeMedia.artist;
    }
    if (key.compare(QStringLiteral("Duration"),
                    Qt::CaseInsensitive) == 0)
    {
        return m_activeMedia.durationMs;
    }
    if (key.compare(QStringLiteral("CoverUrl"),
                    Qt::CaseInsensitive) == 0)
    {
        return m_activeMedia.coverUrl;
    }
    if (key.compare(QStringLiteral("LyricUrl"),
                    Qt::CaseInsensitive) == 0)
    {
        return m_activeMedia.lyricUrl;
    }
    if (key.compare(QStringLiteral("ThumbnailImage"),
                    Qt::CaseInsensitive) == 0
        && !m_activeMedia.coverUrl.isEmpty())
    {
        const QUrl coverUrl(m_activeMedia.coverUrl);
        const QString path = coverUrl.isLocalFile()
            ? coverUrl.toLocalFile()
            : m_activeMedia.coverUrl;
        const QImage image(path);
        if (!image.isNull())
        {
            return image;
        }
    }

    return {};
}

IPlaybackBackend* PlaybackCoordinator::playbackBackend() const
{
    return m_backend;
}

bool PlaybackCoordinator::requestMediaExport(
    quint64 operationId,
    const PlayableMedia& media,
    const QString& destinationPath)
{
    return m_cacheGateway
        && m_cacheGateway->requestPinnedExport(operationId, media, destinationPath);
}

void PlaybackCoordinator::cancelMediaExport(quint64 operationId)
{
    if (m_cacheGateway)
    {
        m_cacheGateway->cancelPinnedExport(operationId);
    }
}

void PlaybackCoordinator::replaceQueue(
    const QVector<PlaybackQueueItem>& items,
    int currentIndex)
{
    m_endStopOwner.clear();
    noteControlIntent();
    cancelAudioOutputReopen(
        QStringLiteral("播放队列已被替换。"));
    m_snapshotPublishingSuspended = true;
    cancelRecovery();
    invalidateSession();
    m_backend->stop();
    m_queue.setItems(items, currentIndex);
    resetMediaState();
    syncQueueSnapshot();
    m_snapshotPublishingSuspended = false;

    publishQueueSnapshot();
    publishCurrentItem();
    publishSnapshot();

    if (m_queue.isEmpty())
    {
        reportError(PlaybackErrorCode::InvalidQueue,
                    QStringLiteral("queue"),
                    QStringLiteral("播放队列中没有可播放的媒体。"));
        return;
    }

    beginCurrentResolution(TransportIntent::Play);
}

void PlaybackCoordinator::clearQueue()
{
    m_endStopOwner.clear();
    noteControlIntent();
    cancelAudioOutputReopen(
        QStringLiteral("播放队列已清空。"));
    m_snapshotPublishingSuspended = true;
    cancelRecovery();
    invalidateSession();
    m_backend->stop();
    m_queue.clear();
    resetMediaState();
    syncQueueSnapshot();
    m_snapshotPublishingSuspended = false;
    publishQueueSnapshot();
    publishSnapshot();
}

void PlaybackCoordinator::restoreQueue(const QVector<PlaybackQueueItem>& items,
                                       int currentIndex, qint64 positionMs)
{
    m_endStopOwner.clear();
    noteControlIntent();
    cancelAudioOutputReopen(QStringLiteral("正在恢复播放队列。"));
    m_snapshotPublishingSuspended = true;
    cancelRecovery();
    invalidateSession();
    m_backend->stop();
    m_queue.setItems(items, currentIndex);
    resetMediaState();
    syncQueueSnapshot();
    m_transportIntent = TransportIntent::Pause;
    if (m_queue.hasCurrent()) {
        m_snapshot.durationMs = qMax<qint64>(0, m_queue.currentItem()->durationMs);
        m_restoredPositionMs = qMax<qint64>(0, positionMs);
        if (m_snapshot.durationMs > 0)
            m_restoredPositionMs = qMin(m_restoredPositionMs, m_snapshot.durationMs);
        m_snapshot.positionMs = m_restoredPositionMs;
        m_snapshot.status = PlaybackStatus::Paused;
    }
    m_snapshotPublishingSuspended = false;
    publishQueueSnapshot();
    if (m_queue.hasCurrent()) publishCurrentItem();
    publishSnapshot();
}

void PlaybackCoordinator::play()
{
    noteControlIntent();
    if (m_audioOutputReopenActive)
    {
        m_audioOutputRestoreIntent = TransportIntent::Play;
        m_transportIntent = TransportIntent::Play;
        return;
    }
    if (!ensureCurrentMedia(QStringLiteral("播放")))
    {
        return;
    }

    if (m_recoveryController->snapshot().active)
    {
        cancelRecovery();
        beginCurrentResolution(TransportIntent::Play);
        return;
    }

    m_transportIntent = TransportIntent::Play;
    m_snapshot.errorText.clear();
    if (!m_activeMediaValid)
    {
        if (m_resolutionPending)
        {
            m_snapshot.status = PlaybackStatus::Resolving;
            publishSnapshot();
            return;
        }
        const qint64 resumePosition = m_restoredPositionMs;
        beginCurrentResolution(m_transportIntent, false, resumePosition);
        return;
    }

    m_backend->play();
}

void PlaybackCoordinator::pause()
{
    m_adaptiveBufferTimer->stop();
    noteControlIntent();
    if (m_audioOutputReopenActive)
    {
        m_audioOutputRestoreIntent = TransportIntent::Pause;
        m_transportIntent = TransportIntent::Pause;
        m_snapshot.status = PlaybackStatus::Paused;
        publishSnapshot();
        return;
    }
    if (!ensureCurrentMedia(QStringLiteral("暂停")))
    {
        return;
    }

    if (m_recoveryController->snapshot().active)
    {
        cancelRecovery();
        invalidateSession();
        m_backend->stop();
        m_transportIntent = TransportIntent::Pause;
        m_snapshot.status = PlaybackStatus::Paused;
        publishSnapshot();
        return;
    }

    m_transportIntent = TransportIntent::Pause;
    m_snapshot.errorText.clear();
    if (!m_activeMediaValid)
    {
        m_snapshot.status = PlaybackStatus::Paused;
        publishSnapshot();
        return;
    }

    m_backend->pause();
}

bool PlaybackCoordinator::armEndStop(QObject* owner)
{
    if (!owner || !m_queue.hasCurrent() || (m_endStopOwner && m_endStopOwner != owner)
        || (m_snapshot.status != PlaybackStatus::Playing && m_snapshot.status != PlaybackStatus::Paused
            && m_snapshot.status != PlaybackStatus::Buffering)) return false;
    m_endStopOwner = owner;
    planNextTrackPrefetch();
    return true;
}

bool PlaybackCoordinator::endStopArmed(const QObject* owner) const
{
    return owner && owner == m_endStopOwner.data();
}

void PlaybackCoordinator::cancelEndStop(QObject* owner)
{
    if (!endStopArmed(owner)) return;
    m_endStopOwner.clear();
    if (m_snapshot.status == PlaybackStatus::Playing) planNextTrackPrefetch();
}

void PlaybackCoordinator::stop()
{
    m_endStopOwner.clear();
    m_restoredPositionMs = -1;
    m_adaptiveBufferTimer->stop();
    m_adaptiveSeekGuard.invalidate();
    m_adaptiveResumePositionMs = -1;
    noteControlIntent();
    cancelAudioOutputReopen(
        QStringLiteral("播放已停止。"));
    if (!ensureCurrentMedia(QStringLiteral("停止")))
    {
        return;
    }

    cancelRecovery();
    m_transportIntent = TransportIntent::Stop;
    m_snapshot.errorText.clear();
    if (!m_activeMediaValid)
    {
        invalidateSession();
        m_snapshot.positionMs = 0;
        m_snapshot.status = PlaybackStatus::Stopped;
        publishSnapshot();
        return;
    }

    m_backend->stop();
}

void PlaybackCoordinator::togglePlayback()
{
    const bool wantsPause =
        m_transportIntent == TransportIntent::Play
        && (m_snapshot.status == PlaybackStatus::Resolving
            || m_snapshot.status == PlaybackStatus::Opening
            || m_snapshot.status == PlaybackStatus::Buffering
            || m_snapshot.status == PlaybackStatus::Recovering
            || m_snapshot.status == PlaybackStatus::Playing);
    if (wantsPause)
    {
        pause();
    }
    else
    {
        play();
    }
}

void PlaybackCoordinator::previous()
{
    noteControlIntent();
    if (!ensureCurrentMedia(QStringLiteral("切换到上一首")))
    {
        return;
    }
    selectIndex(m_snapshot.mode == PlaybackMode::Random
                    ? randomIndex()
                    : adjacentIndex(-1),
                TransportIntent::Play);
}

void PlaybackCoordinator::next()
{
    noteControlIntent();
    if (!ensureCurrentMedia(QStringLiteral("切换到下一首")))
    {
        return;
    }
    const int target =
        m_plannedNextIndex >= 0
            ? m_plannedNextIndex
            : (m_snapshot.mode == PlaybackMode::Random
                   ? randomIndex()
                   : adjacentIndex(1));
    m_plannedNextIndex = -1;
    if (m_prefetcher)
    {
        m_prefetcher->cancel();
    }
    selectIndex(target,
                TransportIntent::Play);
}

void PlaybackCoordinator::playIndex(int index)
{
    noteControlIntent();
    selectIndex(index, TransportIntent::Play);
}

void PlaybackCoordinator::cyclePlaybackMode()
{
    switch (m_snapshot.mode)
    {
    case PlaybackMode::Loop:
        setPlaybackMode(PlaybackMode::Random);
        break;
    case PlaybackMode::Random:
        setPlaybackMode(PlaybackMode::RepeatOne);
        break;
    case PlaybackMode::RepeatOne:
        setPlaybackMode(PlaybackMode::Loop);
        break;
    }
}

void PlaybackCoordinator::setPlaybackMode(PlaybackMode mode)
{
    noteControlIntent();
    if (m_snapshot.mode == mode)
    {
        return;
    }
    m_snapshot.mode = mode;
    publishSnapshot();
    if (m_prefetcher)
    {
        m_prefetcher->cancel();
    }
    m_plannedNextIndex = -1;
    if (m_snapshot.status == PlaybackStatus::Playing)
    {
        planNextTrackPrefetch();
    }
}

void PlaybackCoordinator::seekTo(qint64 positionMs)
{
    m_adaptiveBufferTimer->stop();
    m_adaptiveSeekGuard.invalidate();
    m_adaptiveHasPlayed = false;
    noteControlIntent();
    if (!ensureCurrentMedia(QStringLiteral("跳转")))
    {
        return;
    }
    if (m_restoredPositionMs >= 0) {
        m_restoredPositionMs = qBound<qint64>(0, positionMs,
            m_snapshot.durationMs > 0 ? m_snapshot.durationMs : qMax<qint64>(0, positionMs));
        m_snapshot.positionMs = m_restoredPositionMs;
        m_snapshot.seeking = false;
        publishSnapshot();
        return;
    }
    if (m_adaptiveResumePositionMs >= 0)
    {
        m_adaptiveResumePositionMs = qBound<qint64>(0, positionMs,
            m_snapshot.durationMs > 0 ? m_snapshot.durationMs : qMax<qint64>(0, positionMs));
        m_snapshot.positionMs = m_adaptiveResumePositionMs;
        publishSnapshot();
        return;
    }
    if (!m_activeMediaValid)
    {
        reportError(PlaybackErrorCode::NoCurrentMedia,
                    QStringLiteral("seek"),
                    QStringLiteral("当前媒体尚未解析完成。"));
        return;
    }

    const qint64 upperBound =
        m_snapshot.durationMs > 0
            ? m_snapshot.durationMs
            : qMax<qint64>(0, positionMs);
    m_snapshot.positionMs =
        qBound<qint64>(0, positionMs, upperBound);
    m_snapshot.seeking = false;
    m_snapshot.errorText.clear();
    m_backend->seek(m_snapshot.positionMs);
    publishSnapshot();
}

void PlaybackCoordinator::seekRatio(qreal ratio)
{
    if (m_snapshot.durationMs <= 0)
    {
        reportError(
            PlaybackErrorCode::NoCurrentMedia,
            QStringLiteral("seek"),
            QStringLiteral("当前媒体尚未提供可跳转的时长。"));
        return;
    }

    const qreal boundedRatio = qBound<qreal>(0.0, ratio, 1.0);
    seekTo(qRound64(m_snapshot.durationMs * boundedRatio));
}

void PlaybackCoordinator::previewSeekRatio(qreal ratio)
{
    m_adaptiveBufferTimer->stop();
    if (m_snapshot.durationMs <= 0 || !m_activeMediaValid)
    {
        return;
    }

    const qreal boundedRatio = qBound<qreal>(0.0, ratio, 1.0);
    const qint64 positionMs =
        qRound64(m_snapshot.durationMs * boundedRatio);
    if (m_snapshot.seeking && m_snapshot.positionMs == positionMs)
    {
        return;
    }
    m_snapshot.positionMs = positionMs;
    m_snapshot.seeking = true;
    m_snapshot.errorText.clear();
    publishSnapshot();
}

void PlaybackCoordinator::setVolume(int volume)
{
    noteControlIntent();
    m_snapshot.volume = qBound(0, volume, 100);
    m_backend->setVolume(m_snapshot.volume);
    publishSnapshot();
}

void PlaybackCoordinator::setMuted(bool muted)
{
    noteControlIntent();
    if (m_snapshot.muted == muted)
    {
        return;
    }
    m_snapshot.muted = muted;
    m_backend->setMuted(muted);
    publishSnapshot();
}

void PlaybackCoordinator::reopenForAudioOutput(
    quint64 transactionId,
    const AudioOutputKey& target)
{
    if (transactionId == 0 || !target.isValid())
    {
        emit audioOutputReopenCompleted(
            transactionId,
            false,
            true,
            QStringLiteral("音频输出重开请求无效。"));
        return;
    }
    if (!m_queue.hasCurrent())
    {
        emit audioOutputReopenCompleted(
            transactionId,
            false,
            true,
            QStringLiteral("当前没有可恢复的播放媒体。"));
        return;
    }

    if (m_audioOutputReopenActive)
    {
        cancelAudioOutputReopen(
            QStringLiteral("新的音频输出请求取代了旧请求。"));
    }

    const PlaybackQueueItem* item = m_queue.currentItem();
    if (m_audioOutputIntentTransactionId != transactionId)
    {
        m_audioOutputIntentTransactionId = transactionId;
        m_audioOutputTransactionRestoreIntent = m_transportIntent;
    }
    m_audioOutputReopenActive = true;
    m_audioOutputTransactionId = transactionId;
    m_audioOutputQueueRevision = m_queueRevision;
    m_audioOutputMediaId = item ? recoveryMediaId(*item) : QString();
    m_audioOutputResumePositionMs =
        qMax<qint64>(0, m_snapshot.positionMs);
    m_audioOutputRestoreIntent =
        m_audioOutputTransactionRestoreIntent;
    m_audioOutputTarget = target;
    m_audioOutputSeekPending = true;
    m_audioOutputAwaitingPosition = false;
    cancelRecovery();
    beginCurrentResolution(TransportIntent::Play);
}

void PlaybackCoordinator::connectDependencies()
{
    connect(m_resolver,
            &IMediaSourceResolver::mediaResolved,
            this,
            &PlaybackCoordinator::onMediaResolved);
    connect(m_resolver,
            &IMediaSourceResolver::resolveFailed,
            this,
            &PlaybackCoordinator::onMediaResolveFailed);
    connect(m_backend,
            &IPlaybackBackend::stateChanged,
            this,
            &PlaybackCoordinator::onBackendStateChanged);
    connect(m_backend,
            &IPlaybackBackend::durationChanged,
            this,
            &PlaybackCoordinator::onBackendDurationChanged);
    connect(m_backend,
            &IPlaybackBackend::positionChanged,
            this,
            &PlaybackCoordinator::onBackendPositionChanged);
    connect(m_backend,
            &IPlaybackBackend::bufferingChanged,
            this,
            &PlaybackCoordinator::onBackendBufferingChanged);
    connect(m_backend,
            &IPlaybackBackend::mediaEnded,
            this,
            &PlaybackCoordinator::onBackendMediaEnded);
    connect(m_backend,
            &IPlaybackBackend::errorOccurred,
            this,
            &PlaybackCoordinator::onBackendError);
    connect(m_recoveryController,
            &PlaybackRecoveryController::retryReady,
            this,
            &PlaybackCoordinator::onRecoveryRetryReady);
    connect(m_recoveryController,
            &PlaybackRecoveryController::recoveryChanged,
            this,
            &PlaybackCoordinator::onRecoveryChanged);
    connect(m_recoveryController,
            &PlaybackRecoveryController::recoveryExhausted,
            this,
            &PlaybackCoordinator::onRecoveryExhausted);
}

void PlaybackCoordinator::beginCurrentResolution(
    TransportIntent intent,
    bool recoveryAttempt,
    qint64 adaptiveResumePositionMs)
{
    if (!m_queue.hasCurrent())
    {
        reportError(PlaybackErrorCode::NoCurrentMedia,
                    QStringLiteral("resolve"),
                    QStringLiteral("播放队列为空。"));
        return;
    }

    if (!recoveryAttempt)
    {
        cancelRecovery();
    }
    invalidateSession();
    if (m_audioOutputReopenActive)
    {
        m_audioOutputSessionId = m_sessionId;
    }
    m_backend->stop();
    m_transportIntent = intent;
    resetMediaState();
    m_adaptiveResumePositionMs = adaptiveResumePositionMs;
    if (adaptiveResumePositionMs >= 0) m_snapshot.positionMs = adaptiveResumePositionMs;
    syncQueueSnapshot();
    if (recoveryAttempt)
    {
        m_recoveryAttemptSessionId = m_sessionId;
        m_recoverySeekPending = true;
        m_recoveryAwaitingPosition = false;
        m_snapshot.positionMs =
            m_activeRecoveryTicket.resumePositionMs;
        m_snapshot.status = PlaybackStatus::Recovering;
    }
    else
    {
        m_snapshot.status = PlaybackStatus::Resolving;
    }
    m_snapshot.sessionId = m_sessionId;
    m_resolutionPending = true;
    publishSnapshot();

    const PlaybackQueueItem* item = m_queue.currentItem();
    if (item)
    {
        m_resolver->resolve(m_sessionId, withNetworkHints(*item));
    }
}

bool PlaybackCoordinator::automaticPlayback() const
{
    const auto* item = m_queue.currentItem();
    return item && !item->requestContextId.isEmpty() && !item->url.isLocalFile()
        && (item->requestedQualityProfile.trimmed().isEmpty()
            || item->requestedQualityProfile.trimmed().compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0);
}

PlaybackQueueItem PlaybackCoordinator::withNetworkHints(const PlaybackQueueItem& item)
{
    PlaybackQueueItem request = item;
    if (item.requestContextId.isEmpty() || item.url.isLocalFile()) return request;
    request.requestedQualityProfile = request.requestedQualityProfile.trimmed().toLower();
    if (request.requestedQualityProfile.trimmed().isEmpty()) request.requestedQualityProfile = QStringLiteral("auto");
    if (request.requestedQualityProfile != QStringLiteral("auto")) return request;
    const auto network = m_networkStates.value(item.requestContextId);
    request.networkHints.throughputKbps = network.sampleAge.isValid() && network.sampleAge.elapsed() < 60000
        ? network.throughputKbps : 0;
    request.networkHints.currentProfile = network.currentProfile;
    request.networkHints.rebufferCount = network.rebufferCount;
    request.networkHints.stableSeconds = static_cast<int>(qMin<qint64>(3600, network.stableMs / 1000));
    return request;
}

void PlaybackCoordinator::considerAdaptiveBuffering()
{
    if (!automaticPlayback() || !m_activeMediaValid || m_transportIntent != TransportIntent::Play
        || m_audioOutputReopenActive || m_recoveryController->snapshot().active
        || m_snapshot.seeking || m_adaptiveResumePositionMs >= 0
        || m_activeMedia.qualityProfile == QStringLiteral("speech-saver")) return;
    m_networkStates[m_queue.currentItem()->requestContextId].stableMs = 0;
    if (!m_adaptiveBufferTimer->isActive())
    {
        if (m_prefetcher) m_prefetcher->cancel();
        m_plannedNextIndex = -1;
        m_adaptiveBufferTimer->start(m_adaptiveHasPlayed ? 2000 : 8000);
    }
}

void PlaybackCoordinator::downgradeForBuffering()
{
    if (!automaticPlayback() || !m_activeMediaValid || m_transportIntent != TransportIntent::Play
        || m_audioOutputReopenActive || m_recoveryController->snapshot().active
        || m_snapshot.seeking || m_adaptiveResumePositionMs >= 0
        || (m_snapshot.status != PlaybackStatus::Buffering && m_snapshot.bufferedPercent >= 100)) return;
    const QString profile = m_activeMedia.qualityProfile;
    if (profile != QStringLiteral("balanced") && profile != QStringLiteral("data-saver")) return;
    auto& network = m_networkStates[m_queue.currentItem()->requestContextId];
    network.currentProfile = profile;
    network.rebufferCount = 1;
    network.stableMs = 0;
    const qint64 resumePosition = m_snapshot.positionMs;
    beginCurrentResolution(TransportIntent::Play, false, resumePosition);
}

void PlaybackCoordinator::selectIndex(
    int index,
    TransportIntent intent)
{
    cancelAudioOutputReopen(
        QStringLiteral("当前播放媒体已变化。"));
    if (index < 0 || index >= m_queue.size())
    {
        reportError(
            PlaybackErrorCode::InvalidQueue,
            QStringLiteral("queue"),
            QStringLiteral("无法播放：队列索引无效。"));
        return;
    }

    cancelRecovery();
    m_endStopOwner.clear();
    m_queue.setCurrentIndex(index);
    syncQueueSnapshot();
    publishQueueSnapshot();
    publishCurrentItem();
    beginCurrentResolution(intent);
}

void PlaybackCoordinator::invalidateSession()
{
    m_restoredPositionMs = -1;
    m_adaptiveBufferTimer->stop();
    m_adaptiveSeekGuard.invalidate();
    m_adaptiveResumePositionMs = -1;
    m_adaptiveHasPlayed = false;
    const quint64 previousSession = m_sessionId;
    if (previousSession != 0)
    {
        emit analysisSessionInvalidated(previousSession);
    }
    ++m_sessionId;
    if (m_sessionId == 0)
    {
        ++m_sessionId;
    }
    m_resolver->cancelBefore(m_sessionId);
    m_plannedNextIndex = -1;
    if (m_prefetcher)
    {
        m_prefetcher->cancel();
    }
    if (m_cacheGateway)
    {
        if (previousSession != 0)
        {
            m_cacheGateway->releaseSession(
                previousSession);
        }
        m_cacheGateway->cancelBefore(m_sessionId);
    }
    m_activeMedia = PlayableMedia();
    m_activeMediaValid = false;
    m_backendOpening = false;
    m_resolutionPending = false;
    m_snapshot.sessionId = m_sessionId;
}

void PlaybackCoordinator::resetMediaState()
{
    m_snapshot.positionMs = 0;
    m_snapshot.seeking = false;
    m_snapshot.durationMs =
        m_queue.currentItem()
            ? qMax<qint64>(
                  0,
                  m_queue.currentItem()->durationMs)
            : 0;
    m_snapshot.bufferedPercent = 0;
    m_snapshot.errorText.clear();
    setMetadataAvailable(false);
}

void PlaybackCoordinator::syncQueueSnapshot()
{
    m_snapshot.currentIndex = m_queue.currentIndex();
    m_snapshot.queueSize = m_queue.size();
    m_snapshot.hasCurrent = m_queue.hasCurrent();
    m_snapshot.sessionId = m_sessionId;
    if (const PlaybackQueueItem* item = m_queue.currentItem())
    {
        m_snapshot.currentItem = *item;
        if (m_snapshot.status == PlaybackStatus::Empty)
        {
            m_snapshot.status = PlaybackStatus::Stopped;
        }
    }
    else
    {
        m_snapshot.currentItem = PlaybackQueueItem();
        m_snapshot.status = PlaybackStatus::Empty;
    }
}

void PlaybackCoordinator::publishSnapshot()
{
    if (!m_snapshotPublishingSuspended)
    {
        emit snapshotChanged(m_snapshot);
    }
}

void PlaybackCoordinator::publishQueueSnapshot()
{
    ++m_queueRevision;
    emit queueSnapshotChanged(queueSnapshot());
}

void PlaybackCoordinator::publishCurrentItem()
{
    if (const PlaybackQueueItem* item = m_queue.currentItem())
    {
        emit currentItemChanged(*item);
    }
}

void PlaybackCoordinator::setMetadataAvailable(bool available)
{
    if (m_snapshot.metadataAvailable == available)
    {
        return;
    }
    m_snapshot.metadataAvailable = available;
    emit metadataAvailableChanged(available);
}

int PlaybackCoordinator::adjacentIndex(int offset) const
{
    if (m_queue.isEmpty())
    {
        return -1;
    }
    const int current = qMax(0, m_queue.currentIndex());
    return (current + offset + m_queue.size())
           % m_queue.size();
}

int PlaybackCoordinator::randomIndex() const
{
    if (m_queue.isEmpty())
    {
        return -1;
    }
    if (m_queue.size() == 1)
    {
        return 0;
    }

    const int current = m_queue.currentIndex();
    int candidate = current;
    while (candidate == current)
    {
        candidate =
            QRandomGenerator::global()->bounded(m_queue.size());
    }
    return candidate;
}

void PlaybackCoordinator::planNextTrackPrefetch()
{
    const auto* current = m_queue.currentItem();
    const int measured = current ? m_networkStates.value(current->requestContextId).throughputKbps : 0;
    const bool weakNetwork = automaticPlayback()
        && (m_activeMedia.qualityProfile == QStringLiteral("speech-saver") || (measured > 0 && measured < 192));
    if (!m_prefetcher
        || m_endStopOwner
        || weakNetwork
        || m_queue.size() <= 1
        || m_snapshot.mode == PlaybackMode::RepeatOne)
    {
        m_plannedNextIndex = -1;
        if (m_prefetcher)
        {
            m_prefetcher->cancel();
        }
        return;
    }

    const int candidate =
        m_snapshot.mode == PlaybackMode::Random
            ? randomIndex()
            : adjacentIndex(1);
    const PlaybackQueueItem* item =
        m_queue.itemAt(candidate);
    if (!item)
    {
        m_plannedNextIndex = -1;
        m_prefetcher->cancel();
        return;
    }
    m_plannedNextIndex = candidate;
    m_prefetcher->schedule(m_sessionId, withNetworkHints(*item));
}

bool PlaybackCoordinator::beginRecovery(
    PlaybackRecoveryFailureCode failureCode,
    PlaybackErrorCode finalErrorCode,
    const QString& stage,
    const QString& message,
    bool recoverable)
{
    const PlaybackQueueItem* item = m_queue.currentItem();
    if (!item)
    {
        return false;
    }

    const QString scheme = item->url.scheme().toLower();
    const bool httpSource =
        scheme == QStringLiteral("http")
        || scheme == QStringLiteral("https");
    PlaybackRecoveryRequest request;
    request.failureCode = failureCode;
    request.sourceKind =
        m_activeMediaValid
            ? m_activeMedia.sourceKind
            : (httpSource ? MediaSourceKind::Http
                          : MediaSourceKind::Local);
    request.sourceUrl = item->url;
    request.playbackSessionId = m_sessionId;
    request.queueRevision = m_queueRevision;
    request.queueIndex = m_queue.currentIndex();
    request.mediaId = recoveryMediaId(*item);
    request.resumePositionMs = m_snapshot.positionMs;
    request.recoverable = recoverable;
    request.playbackRequested =
        m_transportIntent == TransportIntent::Play;

    const PlaybackRecoverySnapshot before =
        m_recoveryController->snapshot();
    if (!before.active
        || !recoveryMatchesCurrentQueue(
            m_recoveryController->currentTicket()))
    {
        m_recoveryFinalError =
            PlaybackError{finalErrorCode,
                          stage,
                          m_sessionId,
                          item->musicId,
                          message,
                          recoverable};
    }

    const bool wasSuspended = m_snapshotPublishingSuspended;
    m_snapshotPublishingSuspended = true;
    const PlaybackRecoveryDecision decision =
        m_recoveryController->considerFailure(request);

    if (decision == PlaybackRecoveryDecision::Rejected)
    {
        m_recoveryController->cancel();
        clearRecoveryAttemptState();
        m_recoveryFinalError = PlaybackError();
    }

    if (decision == PlaybackRecoveryDecision::Waiting)
    {
        clearRecoveryAttemptState();
        m_activeRecoveryTicket =
            m_recoveryController->currentTicket();
        invalidateSession();
        m_backend->stop();
        m_resolutionPending = false;
        m_snapshot.status = PlaybackStatus::Recovering;
        m_snapshot.positionMs =
            m_activeRecoveryTicket.resumePositionMs;
        m_snapshot.errorText.clear();
    }

    m_snapshotPublishingSuspended = wasSuspended;
    if (!wasSuspended
        && decision != PlaybackRecoveryDecision::Rejected)
    {
        publishSnapshot();
    }
    return decision != PlaybackRecoveryDecision::Rejected;
}

void PlaybackCoordinator::cancelRecovery()
{
    const bool wasSuspended = m_snapshotPublishingSuspended;
    m_snapshotPublishingSuspended = true;
    m_recoveryController->cancel();
    clearRecoveryAttemptState();
    m_recoveryFinalError = PlaybackError();
    m_snapshot.recoveryAttempt = 0;
    m_snapshot.recoveryMaxAttempts = 0;
    m_snapshot.nextRetryDelayMs = 0;
    m_snapshotPublishingSuspended = wasSuspended;
}

void PlaybackCoordinator::completeRecovery()
{
    const quint64 recoveryId =
        m_activeRecoveryTicket.recoveryId;
    if (recoveryId == 0)
    {
        return;
    }

    clearRecoveryAttemptState();
    m_recoveryFinalError = PlaybackError();
    m_snapshot.status = PlaybackStatus::Playing;
    m_snapshot.errorText.clear();
    m_recoveryController->markSucceeded(recoveryId);
    if (m_plannedNextIndex < 0)
    {
        planNextTrackPrefetch();
    }
}

bool PlaybackCoordinator::recoveryMatchesCurrentQueue(
    const PlaybackRecoveryTicket& ticket) const
{
    const PlaybackQueueItem* item = m_queue.currentItem();
    return ticket.isValid()
           && item
           && ticket.queueRevision == m_queueRevision
           && ticket.queueIndex == m_queue.currentIndex()
           && ticket.mediaId == recoveryMediaId(*item);
}

void PlaybackCoordinator::clearRecoveryAttemptState()
{
    m_activeRecoveryTicket = PlaybackRecoveryTicket();
    m_recoveryAttemptSessionId = 0;
    m_recoverySeekPending = false;
    m_recoveryAwaitingPosition = false;
}

bool PlaybackCoordinator::acceptsSession(
    quint64 sessionId) const
{
    return sessionId != 0 && sessionId == m_sessionId;
}

bool PlaybackCoordinator::ensureCurrentMedia(
    const QString& action)
{
    if (m_queue.hasCurrent())
    {
        return true;
    }

    reportError(
        PlaybackErrorCode::NoCurrentMedia,
        QStringLiteral("command"),
        QStringLiteral("无法%1：播放队列为空。").arg(action));
    return false;
}

void PlaybackCoordinator::reportError(
    PlaybackErrorCode code,
    const QString& stage,
    const QString& message,
    bool recoverable)
{
    if (code == PlaybackErrorCode::Cancelled)
    {
        return;
    }

    m_snapshot.errorText = message;
    if (code == PlaybackErrorCode::ResolveFailed
        || code == PlaybackErrorCode::OpenFailed
        || code == PlaybackErrorCode::PlaybackFailed)
    {
        m_snapshot.status = PlaybackStatus::Failed;
    }

    const QString mediaId =
        m_queue.currentItem()
            ? m_queue.currentItem()->musicId
            : QString();
    emit errorOccurred(
        PlaybackError{code,
                      stage,
                      m_sessionId,
                      mediaId,
                      message,
                      recoverable});
    publishSnapshot();
}

void PlaybackCoordinator::onMediaResolved(
    quint64 sessionId,
    const PlayableMedia& media)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }
    if (!media.isValid())
    {
        beginRecovery(
            PlaybackRecoveryFailureCode::InvalidSource,
            PlaybackErrorCode::ResolveFailed,
            QStringLiteral("resolve"),
            QStringLiteral("解析器返回了无效的媒体描述。"),
            false);
        reportError(PlaybackErrorCode::ResolveFailed,
                    QStringLiteral("resolve"),
                    QStringLiteral("解析器返回了无效的媒体描述。"));
        return;
    }

    if (m_cacheGateway)
    {
        m_cacheGateway->requestPlaybackLease(
            sessionId,
            media);
        return;
    }
    openResolvedMedia(sessionId, media);
}

void PlaybackCoordinator::openResolvedMedia(
    quint64 sessionId,
    const PlayableMedia& media)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }
    m_resolutionPending = false;
    m_activeMedia = media;
    m_activeMediaValid = true;
    if (automaticPlayback())
    {
        auto& network = m_networkStates[m_queue.currentItem()->requestContextId];
        if (network.currentProfile != media.qualityProfile) network.stableMs = 0;
        network.currentProfile = media.qualityProfile;
        network.rebufferCount = 0;
    }
    if (media.durationMs > 0)
    {
        m_snapshot.durationMs = media.durationMs;
    }
    setMetadataAvailable(true);
    m_snapshot.status =
        m_recoveryController->snapshot().active
            && sessionId == m_recoveryAttemptSessionId
            ? PlaybackStatus::Recovering
            : PlaybackStatus::Opening;
    publishSnapshot();

    m_backend->setVolume(m_snapshot.volume);
    m_backend->setMuted(m_snapshot.muted);
    m_backendOpening = true;
    const bool opened = m_backend->open(sessionId, media);
    m_backendOpening = false;
    if (!opened || !acceptsSession(sessionId))
    {
        m_activeMedia = PlayableMedia();
        m_activeMediaValid = false;
        setMetadataAvailable(false);
        return;
    }
    emit analysisMediaChanged(sessionId, media);

    switch (m_transportIntent)
    {
    case TransportIntent::Play:
        m_backend->play();
        break;
    case TransportIntent::Pause:
        m_snapshot.status = PlaybackStatus::Paused;
        publishSnapshot();
        break;
    case TransportIntent::Stop:
        m_snapshot.status = PlaybackStatus::Stopped;
        publishSnapshot();
        break;
    }
}

void PlaybackCoordinator::connectCacheGateway()
{
    if (!m_cacheGateway)
    {
        return;
    }
    connect(m_cacheGateway, &MediaCacheGateway::playbackThroughputMeasured, this,
        [this](quint64 sessionId, int kbps) {
            if (!acceptsSession(sessionId) || !automaticPlayback() || kbps <= 0) return;
            auto& network = m_networkStates[m_queue.currentItem()->requestContextId];
            // Falling throughput takes effect immediately; recovery is deliberately smoothed.
            network.throughputKbps = network.throughputKbps <= 0 || kbps < network.throughputKbps
                ? kbps : (network.throughputKbps * 85 + kbps * 15) / 100;
            network.sampleAge.restart();
            if (kbps < 192 && m_prefetcher && m_plannedNextIndex >= 0)
            {
                m_prefetcher->cancel();
                m_plannedNextIndex = -1;
            }
        });
    connect(m_cacheGateway,
            &MediaCacheGateway::leaseReady,
            this,
            &PlaybackCoordinator::onCacheLeaseReady);
    connect(m_cacheGateway,
            &MediaCacheGateway::leaseBypassed,
            this,
            &PlaybackCoordinator::onCacheLeaseBypassed);
    connect(m_cacheGateway,
            &MediaCacheGateway::offlineLeaseUnavailable,
            this,
            &PlaybackCoordinator::
                onOfflineLeaseUnavailable);
    connect(m_cacheGateway,
            &MediaCacheGateway::exportProgress,
            this,
            &PlaybackCoordinator::mediaExportProgress);
    connect(m_cacheGateway,
            &MediaCacheGateway::exportReady,
            this,
            &PlaybackCoordinator::mediaExportReady);
    connect(m_cacheGateway,
            &MediaCacheGateway::exportFailed,
            this,
            &PlaybackCoordinator::mediaExportFailed);
}

void PlaybackCoordinator::onCacheLeaseReady(
    quint64 sessionId,
    const PlayableMedia& media)
{
    if (!acceptsSession(sessionId))
    {
        m_cacheGateway->releaseSession(sessionId);
        return;
    }
    openResolvedMedia(sessionId, media);
}

void PlaybackCoordinator::onCacheLeaseBypassed(
    quint64 sessionId,
    const PlayableMedia& media)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }
    if (media.requestContext.isValid())
    {
        m_resolutionPending = false;
        reportError(
            PlaybackErrorCode::ResolveFailed,
            QStringLiteral("lan-cache"),
            QStringLiteral(
                "局域网媒体必须通过受信任缓存通道播放。"),
            false);
        return;
    }
    openResolvedMedia(sessionId, media);
}

void PlaybackCoordinator::onOfflineLeaseUnavailable(
    quint64 sessionId,
    const MediaCacheError& cacheError)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }
    if (m_audioOutputReopenActive
        && sessionId == m_audioOutputSessionId)
    {
        failAudioOutputReopen(
            cacheError.message.isEmpty()
                ? QStringLiteral("切换输出时无法取得媒体缓存。")
                : cacheError.message);
        return;
    }
    m_resolutionPending = false;
    const QString message =
        cacheError.message.isEmpty()
            ? QStringLiteral(
                  "网络不可用，且没有完整离线缓存。")
            : cacheError.message;
    if (beginRecovery(recoveryCode(cacheError.code),
                      PlaybackErrorCode::ResolveFailed,
                      QStringLiteral("offline-cache"),
                      message,
                      cacheError.recoverable))
    {
        return;
    }
    reportError(PlaybackErrorCode::ResolveFailed,
                QStringLiteral("offline-cache"),
                message,
                cacheError.recoverable);
}

void PlaybackCoordinator::onMediaResolveFailed(
    quint64 sessionId,
    const MediaResolveError& error)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }
    if (m_audioOutputReopenActive
        && sessionId == m_audioOutputSessionId)
    {
        failAudioOutputReopen(
            error.message.isEmpty()
                ? QStringLiteral("切换输出时无法重新解析媒体。")
                : error.message);
        return;
    }

    const PlaybackQueueItem* item = m_queue.currentItem();
    const bool remoteContextUnavailable = item
        && !item->requestContextId.isEmpty()
        && error.code == MediaResolveErrorCode::AuthenticationRequired;
    if ((error.code == MediaResolveErrorCode::NetworkUnavailable
         || remoteContextUnavailable)
        && m_cacheGateway)
    {
        if (item)
        {
            PlayableMedia offlineTemplate;
            offlineTemplate.mediaId = item->musicId;
            offlineTemplate.sourceKind =
                MediaSourceKind::Http;
            offlineTemplate.title = item->title;
            offlineTemplate.artist = item->artist;
            offlineTemplate.album = item->album;
            offlineTemplate.durationMs =
                item->durationMs;
            offlineTemplate.coverUrl = item->coverUrl;
            offlineTemplate.lyricUrl = item->lyricUrl;
            offlineTemplate.qualityProfile =
                item->quality;
            m_cacheGateway->requestOfflineLease(
                sessionId,
                offlineTemplate);
            return;
        }
    }

    m_resolutionPending = false;
    const QString message =
        error.message.isEmpty()
            ? QStringLiteral("媒体解析失败。")
            : error.message;
    if (beginRecovery(recoveryCode(error.code),
                      PlaybackErrorCode::ResolveFailed,
                      QStringLiteral("resolve"),
                      message,
                      error.recoverable))
    {
        return;
    }
    reportError(PlaybackErrorCode::ResolveFailed,
                QStringLiteral("resolve"),
                message,
                error.recoverable);
}

void PlaybackCoordinator::onBackendStateChanged(
    quint64 sessionId,
    PlaybackBackendState state)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }
    if (state == PlaybackBackendState::Playing)
    {
        m_adaptiveBufferTimer->stop();
        m_adaptiveHasPlayed = true;
        if (m_adaptiveResumePositionMs >= 0)
        {
            const qint64 target = m_adaptiveResumePositionMs;
            m_adaptiveResumePositionMs = -1;
            m_adaptiveSeekTargetMs = target;
            m_adaptiveSeekGuard.start();
            m_backend->seek(target);
        }
    }
    else if (state == PlaybackBackendState::Buffering) considerAdaptiveBuffering();
    else m_adaptiveBufferTimer->stop();

    if (m_audioOutputReopenActive
        && sessionId == m_audioOutputSessionId)
    {
        if (!audioOutputReopenMatchesCurrentQueue())
        {
            failAudioOutputReopen(
                QStringLiteral("播放队列已变化，音频输出切换已取消。"));
            return;
        }

        m_snapshot.status =
            coordinatorStatus(state, m_snapshot.hasCurrent);
        if (state == PlaybackBackendState::Playing
            && m_audioOutputSeekPending)
        {
            m_audioOutputSeekPending = false;
            if (m_audioOutputResumePositionMs <= 0)
            {
                completeAudioOutputReopen();
                return;
            }
            m_audioOutputAwaitingPosition = true;
            publishSnapshot();
            m_backend->seek(m_audioOutputResumePositionMs);
            return;
        }
        publishSnapshot();
        return;
    }

    const bool recovering =
        m_recoveryController->snapshot().active
        && sessionId == m_recoveryAttemptSessionId;
    if (recovering)
    {
        m_snapshot.status = PlaybackStatus::Recovering;
        if (state == PlaybackBackendState::Playing
            && m_recoverySeekPending)
        {
            m_recoverySeekPending = false;
            const qint64 resumePosition =
                m_activeRecoveryTicket.resumePositionMs;
            if (resumePosition <= 0)
            {
                completeRecovery();
                return;
            }
            m_recoveryAwaitingPosition = true;
            publishSnapshot();
            m_backend->seek(resumePosition);
            return;
        }
        publishSnapshot();
        return;
    }

    m_snapshot.status =
        coordinatorStatus(state, m_snapshot.hasCurrent);
    publishSnapshot();
    if (m_snapshot.status == PlaybackStatus::Playing
        && m_plannedNextIndex < 0)
    {
        planNextTrackPrefetch();
    }
}

void PlaybackCoordinator::onBackendDurationChanged(
    quint64 sessionId,
    qint64 durationMs)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }

    const qint64 normalized = qMax<qint64>(0, durationMs);
    if (normalized == 0 && m_snapshot.durationMs > 0)
    {
        return;
    }
    if (m_snapshot.durationMs == normalized)
    {
        return;
    }
    m_snapshot.durationMs = normalized;
    publishSnapshot();
}

void PlaybackCoordinator::onBackendPositionChanged(
    quint64 sessionId,
    qint64 positionMs)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }
    if (m_snapshot.seeking || m_adaptiveResumePositionMs >= 0)
    {
        return;
    }

    const qint64 normalized = qMax<qint64>(0, positionMs);
    if (m_adaptiveSeekGuard.isValid())
    {
        // VLC can report positions from its opening-at-zero phase after an asynchronous seek.
        if (m_adaptiveSeekGuard.elapsed() < 5000 && normalized < m_adaptiveSeekTargetMs - 1500) return;
        m_adaptiveSeekGuard.invalidate();
    }
    const qint64 delta = normalized - m_snapshot.positionMs;
    if (automaticPlayback() && m_snapshot.status == PlaybackStatus::Playing && delta > 0 && delta <= 2000)
        m_networkStates[m_queue.currentItem()->requestContextId].stableMs += delta;
    if (m_snapshot.positionMs == normalized
        && !m_recoveryAwaitingPosition)
    {
        return;
    }
    m_snapshot.positionMs = normalized;
    if (m_audioOutputReopenActive
        && m_audioOutputAwaitingPosition
        && sessionId == m_audioOutputSessionId)
    {
        const qint64 target = m_audioOutputResumePositionMs;
        if (target <= 0
            || qAbs(normalized - target) <= 5000
            || normalized > target)
        {
            completeAudioOutputReopen();
            return;
        }
    }
    if (m_recoveryAwaitingPosition
        && sessionId == m_recoveryAttemptSessionId)
    {
        const qint64 target =
            m_activeRecoveryTicket.resumePositionMs;
        if (target <= 0
            || qAbs(normalized - target) <= 5000
            || normalized > target)
        {
            completeRecovery();
            return;
        }
    }
    publishSnapshot();
}

void PlaybackCoordinator::onBackendBufferingChanged(
    quint64 sessionId,
    int percent)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }

    const int normalized = qBound(0, percent, 100);
    if (normalized < 100) considerAdaptiveBuffering();
    else m_adaptiveBufferTimer->stop();
    if (m_snapshot.bufferedPercent == normalized)
    {
        return;
    }
    m_snapshot.bufferedPercent = normalized;
    publishSnapshot();
}

void PlaybackCoordinator::onBackendMediaEnded(
    quint64 sessionId)
{
    if (!acceptsSession(sessionId)
        || !m_queue.hasCurrent())
    {
        return;
    }

    m_snapshot.status = PlaybackStatus::Ended;
    cancelRecovery();
    publishSnapshot();
    if (!acceptsSession(sessionId)) return;
    if (m_endStopOwner) {
        stop();
        return;
    }
    if (m_snapshot.mode == PlaybackMode::RepeatOne)
    {
        beginCurrentResolution(TransportIntent::Play);
        return;
    }

    selectIndex(
        m_plannedNextIndex >= 0
            ? m_plannedNextIndex
            : (m_snapshot.mode == PlaybackMode::Random
                   ? randomIndex()
                   : adjacentIndex(1)),
        TransportIntent::Play);
}

void PlaybackCoordinator::onBackendError(
    quint64 sessionId,
    const PlaybackBackendError& error)
{
    if (!acceptsSession(sessionId))
    {
        return;
    }

    if (m_audioOutputReopenActive
        && sessionId == m_audioOutputSessionId)
    {
        failAudioOutputReopen(
            error.message.isEmpty()
                ? QStringLiteral("切换音频输出时播放后端失败。")
                : error.message);
        return;
    }

    const bool opening = m_backendOpening;
    const QString stage =
        opening ? QStringLiteral("open")
                : QStringLiteral("playback");
    const QString message =
        error.message.isEmpty()
            ? QStringLiteral("播放后端发生未知错误。")
            : error.message;
    if (beginRecovery(
            opening
                ? PlaybackRecoveryFailureCode::BackendOpen
                : PlaybackRecoveryFailureCode::BackendPlayback,
            opening ? PlaybackErrorCode::OpenFailed
                    : PlaybackErrorCode::PlaybackFailed,
            stage,
            message,
            error.recoverable))
    {
        return;
    }
    reportError(opening ? PlaybackErrorCode::OpenFailed
                        : PlaybackErrorCode::PlaybackFailed,
                stage,
                message,
                error.recoverable);
}

void PlaybackCoordinator::onRecoveryRetryReady(
    const PlaybackRecoveryTicket& ticket)
{
    if (!recoveryMatchesCurrentQueue(ticket)
        || m_transportIntent != TransportIntent::Play
        || !m_recoveryController->snapshot().active)
    {
        cancelRecovery();
        return;
    }

    m_activeRecoveryTicket = ticket;
    beginCurrentResolution(TransportIntent::Play, true);
}

void PlaybackCoordinator::onRecoveryChanged(
    const PlaybackRecoverySnapshot& recovery)
{
    m_snapshot.recoveryAttempt = recovery.attempt;
    m_snapshot.recoveryMaxAttempts = recovery.maxAttempts;
    m_snapshot.nextRetryDelayMs = recovery.nextRetryDelayMs;
    if (recovery.active)
    {
        m_snapshot.status = PlaybackStatus::Recovering;
    }
    publishSnapshot();
}

void PlaybackCoordinator::onRecoveryExhausted(
    const PlaybackRecoveryTicket& ticket)
{
    if (!recoveryMatchesCurrentQueue(ticket))
    {
        clearRecoveryAttemptState();
        return;
    }

    const PlaybackError finalError = m_recoveryFinalError;
    clearRecoveryAttemptState();
    m_recoveryFinalError = PlaybackError();
    invalidateSession();
    m_backend->stop();
    reportError(finalError.code,
                finalError.stage.isEmpty()
                    ? QStringLiteral("recovery")
                    : finalError.stage,
                finalError.message.isEmpty()
                    ? QStringLiteral(
                          "在线媒体恢复失败，请稍后重试。")
                    : finalError.message,
                finalError.recoverable);
}

void PlaybackCoordinator::completeAudioOutputReopen()
{
    if (!m_audioOutputReopenActive)
    {
        return;
    }

    const quint64 transactionId = m_audioOutputTransactionId;
    const TransportIntent restoreIntent =
        m_audioOutputRestoreIntent;
    m_audioOutputReopenActive = false;
    m_audioOutputSeekPending = false;
    m_audioOutputAwaitingPosition = false;
    m_audioOutputTransactionId = 0;
    m_audioOutputQueueRevision = 0;
    m_audioOutputSessionId = 0;
    m_audioOutputMediaId.clear();
    m_audioOutputResumePositionMs = 0;
    m_audioOutputTarget = {};
    m_audioOutputIntentTransactionId = 0;
    m_transportIntent = restoreIntent;

    switch (restoreIntent)
    {
    case TransportIntent::Play:
        m_snapshot.status = PlaybackStatus::Playing;
        break;
    case TransportIntent::Pause:
        m_backend->pause();
        m_snapshot.status = PlaybackStatus::Paused;
        break;
    case TransportIntent::Stop:
        m_backend->stop();
        m_snapshot.status = PlaybackStatus::Stopped;
        break;
    }
    publishSnapshot();
    emit audioOutputReopenCompleted(transactionId,
                                    true,
                                    false,
                                    {});
}

void PlaybackCoordinator::failAudioOutputReopen(
    const QString& errorText,
    bool cancelled)
{
    if (!m_audioOutputReopenActive)
    {
        return;
    }
    const quint64 transactionId = m_audioOutputTransactionId;
    m_audioOutputReopenActive = false;
    m_audioOutputSeekPending = false;
    m_audioOutputAwaitingPosition = false;
    m_audioOutputTransactionId = 0;
    m_audioOutputQueueRevision = 0;
    m_audioOutputSessionId = 0;
    m_audioOutputMediaId.clear();
    m_audioOutputResumePositionMs = 0;
    m_audioOutputTarget = {};
    if (!cancelled)
    {
        m_snapshot.status = PlaybackStatus::Failed;
        m_snapshot.errorText = errorText;
        publishSnapshot();
    }
    emit audioOutputReopenCompleted(transactionId,
                                    false,
                                    cancelled,
                                    errorText);
}

void PlaybackCoordinator::cancelAudioOutputReopen(
    const QString& reason)
{
    if (!m_audioOutputReopenActive)
    {
        return;
    }
    failAudioOutputReopen(
        reason.isEmpty()
            ? QStringLiteral("音频输出切换已取消。")
            : reason,
        true);
}

bool PlaybackCoordinator::audioOutputReopenMatchesCurrentQueue() const
{
    const PlaybackQueueItem* item = m_queue.currentItem();
    return m_audioOutputReopenActive
           && item
           && m_queueRevision == m_audioOutputQueueRevision
           && recoveryMediaId(*item) == m_audioOutputMediaId;
}
