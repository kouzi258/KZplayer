#include "media_cache/mediacachegateway.h"

#include "media_cache/mediacachekey.h"
#include "media_cache/mediacacheworker.h"

#include <QDateTime>
#include <QList>
#include <QMetaObject>
#include <QThread>

#include <utility>

namespace
{
constexpr qint64 kPlaybackLeaseLifetimeMs =
    6LL * 60 * 60 * 1000;

bool isStrongEtag(const QString& value)
{
    const QString etag = value.trimmed();
    return etag.size() >= 2
           && etag.startsWith(QLatin1Char('"'))
           && etag.endsWith(QLatin1Char('"'))
           && !etag.startsWith(
               QStringLiteral("W/"),
               Qt::CaseInsensitive);
}
}

MediaCacheGateway::MediaCacheGateway(QObject* parent)
    : QObject(parent)
{
    qRegisterMetaType<PlayableMedia>();
    qRegisterMetaType<MediaCacheConfig>();
    qRegisterMetaType<CacheMediaSource>();
    qRegisterMetaType<MediaCacheError>();
    qRegisterMetaType<MediaCacheDiagnostics>();
    qRegisterMetaType<MediaCacheHealthSnapshot>();
}

MediaCacheGateway::~MediaCacheGateway()
{
    shutdown();
}

void MediaCacheGateway::start(
    const MediaCacheConfig& config)
{
    shutdown();
    m_config = config.normalized();
    m_lastError.clear();
    if (!m_config.enabled)
    {
        m_state = State::Stopped;
        publishHealth();
        return;
    }

    m_thread = new QThread(this);
    m_thread->setObjectName(
        QStringLiteral("QtMusicMediaCache"));
    m_worker = new MediaCacheWorker();
    m_worker->moveToThread(m_thread);
    connect(m_thread,
            &QThread::finished,
            m_worker,
            &QObject::deleteLater);
    connect(this,
            &MediaCacheGateway::initializeWorker,
            m_worker,
            &MediaCacheWorker::initialize,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheGateway::ensureMediaOnWorker,
            m_worker,
            &MediaCacheWorker::ensureMedia,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheGateway::createLeaseOnWorker,
            m_worker,
            &MediaCacheWorker::createPlaybackLease,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheGateway::createOfflineLeaseOnWorker,
            m_worker,
            &MediaCacheWorker::createOfflinePlaybackLease,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheGateway::revokeSessionOnWorker,
            m_worker,
            &MediaCacheWorker::revokeSession,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheGateway::forgetMediaOnWorker,
            m_worker,
            &MediaCacheWorker::forgetMedia,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheGateway::prefetchChunksOnWorker,
            m_worker,
            &MediaCacheWorker::prefetchFirstChunks,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheGateway::exportMediaOnWorker,
            m_worker,
            &MediaCacheWorker::exportCompleteMedia,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheGateway::cancelRequestOnWorker,
            m_worker,
            &MediaCacheWorker::cancelRequest,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::initialized,
            this,
            &MediaCacheGateway::onWorkerInitialized,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::mediaReady,
            this,
            &MediaCacheGateway::onMediaReady,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::playbackLeaseReady,
            this,
            &MediaCacheGateway::onPlaybackLeaseReady,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::offlinePlaybackLeaseReady,
            this,
            &MediaCacheGateway::onOfflinePlaybackLeaseReady,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::requestFailed,
            this,
            &MediaCacheGateway::onWorkerRequestFailed,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::requestCompleted,
            this,
            &MediaCacheGateway::onWorkerRequestCompleted,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::exportProgress,
            this,
            &MediaCacheGateway::onWorkerExportProgress,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::exportReady,
            this,
            &MediaCacheGateway::onWorkerExportReady,
            Qt::QueuedConnection);
    connect(m_worker,
            &MediaCacheWorker::diagnosticsChanged,
            this,
            &MediaCacheGateway::onWorkerDiagnosticsChanged,
            Qt::QueuedConnection);
    connect(m_worker, &MediaCacheWorker::playbackThroughputMeasured, this,
        [this](const QString& cacheKey, int kbps) {
            // Downloads/prefetches have no active playback lease and cannot affect selection.
            const auto sessions = m_activeSessions;
            for (auto it = sessions.cbegin(); it != sessions.cend(); ++it)
                if (it.value() == cacheKey) emit playbackThroughputMeasured(it.key(), kbps);
        }, Qt::QueuedConnection);

    m_state = State::Starting;
    m_thread->start();
    emit initializeWorker(m_config);
    publishHealth();
}

void MediaCacheGateway::requestPlaybackLease(
    quint64 sessionId,
    const PlayableMedia& media)
{
    if (sessionId == 0
        || !media.isValid()
        || !isCacheEligible(media)
        || m_state == State::Stopped
        || m_state == State::Unavailable)
    {
        emit leaseBypassed(sessionId, media);
        return;
    }

    releaseSession(sessionId);
    const quint64 requestId = nextRequestId();
    PendingLease pending;
    pending.requestId = requestId;
    pending.sessionId = sessionId;
    pending.originalMedia = media;
    m_pending.insert(requestId, pending);
    m_sessionRequests.insert(sessionId, requestId);
    if (m_state == State::Ready)
    {
        dispatchPending();
    }
    publishHealth();
}

void MediaCacheGateway::requestOfflineLease(
    quint64 sessionId,
    const PlayableMedia& mediaTemplate)
{
    if (sessionId == 0
        || mediaTemplate.mediaId.trimmed().isEmpty()
        || m_state == State::Stopped
        || m_state == State::Unavailable)
    {
        emit offlineLeaseUnavailable(
            sessionId,
            MediaCacheError{
                MediaCacheErrorCode::CacheUnavailable,
                QStringLiteral(
                    "离线媒体缓存不可用。"),
                true});
        return;
    }

    releaseSession(sessionId);
    const quint64 requestId = nextRequestId();
    PendingLease pending;
    pending.requestId = requestId;
    pending.sessionId = sessionId;
    pending.originalMedia = mediaTemplate;
    pending.offline = true;
    m_pending.insert(requestId, pending);
    m_sessionRequests.insert(sessionId, requestId);
    if (m_state == State::Ready)
    {
        dispatchPending();
    }
    publishHealth();
}

void MediaCacheGateway::prefetchMedia(
    quint64 generation,
    const PlayableMedia& media)
{
    cancelPrefetch();
    if (generation == 0
        || m_state == State::Stopped
        || m_state == State::Unavailable
        || !isCacheEligible(media))
    {
        return;
    }

    const quint64 requestId = nextRequestId();
    m_prefetches.insert(
        requestId,
        PendingPrefetch{
            requestId,
            generation,
            media,
            {},
            false,
            false});
    if (m_state == State::Ready)
    {
        dispatchPending();
    }
    publishHealth();
}

bool MediaCacheGateway::requestPinnedExport(
    quint64 operationId,
    const PlayableMedia& media,
    const QString& destinationPath)
{
    if (operationId == 0 || destinationPath.trimmed().isEmpty()
        || m_exportOperations.contains(operationId)
        || !isCacheEligible(media)
        || m_state == State::Stopped
        || m_state == State::Unavailable)
    {
        return false;
    }
    const quint64 requestId = nextRequestId();
    m_exports.insert(requestId, PendingExport{
        requestId, operationId, media, destinationPath, {}, false});
    m_exportOperations.insert(operationId, requestId);
    if (m_state == State::Ready)
    {
        dispatchPending();
    }
    publishHealth();
    return true;
}

void MediaCacheGateway::cancelPinnedExport(quint64 operationId)
{
    const quint64 requestId = m_exportOperations.take(operationId);
    if (requestId == 0)
    {
        return;
    }
    const PendingExport pending = m_exports.take(requestId);
    if (m_worker && pending.ensureDispatched)
    {
        emit cancelRequestOnWorker(requestId);
    }
    forgetIfUnreferenced(pending.cacheKey);
    publishHealth();
}

void MediaCacheGateway::cancelPrefetch()
{
    const QList<PendingPrefetch> prefetches =
        m_prefetches.values();
    m_prefetches.clear();
    for (const PendingPrefetch& prefetch : prefetches)
    {
        if (prefetch.chunksDispatched && m_worker)
        {
            emit cancelRequestOnWorker(
                prefetch.requestId);
        }
        forgetIfUnreferenced(prefetch.cacheKey);
    }
    publishHealth();
}

void MediaCacheGateway::cancelBefore(quint64 sessionId)
{
    QVector<quint64> pendingSessions;
    for (auto pending = m_pending.cbegin();
         pending != m_pending.cend();
         ++pending)
    {
        if (pending->sessionId < sessionId)
        {
            pendingSessions.append(pending->sessionId);
        }
    }
    for (const quint64 pendingSession : pendingSessions)
    {
        releaseSession(pendingSession);
    }

    const QList<quint64> active =
        m_activeSessions.keys();
    for (const quint64 activeSession : active)
    {
        if (activeSession < sessionId)
        {
            releaseSession(activeSession);
        }
    }
}

void MediaCacheGateway::releaseSession(quint64 sessionId)
{
    const quint64 requestId =
        m_sessionRequests.take(sessionId);
    if (requestId != 0)
    {
        m_pending.remove(requestId);
    }
    const QString cacheKey =
        m_activeSessions.take(sessionId);
    if (!cacheKey.isEmpty() && m_worker)
    {
        emit revokeSessionOnWorker(sessionId);
        forgetIfUnreferenced(cacheKey);
    }
    publishHealth();
}

void MediaCacheGateway::shutdown()
{
    if (!m_exports.isEmpty())
    {
        MediaCacheError error;
        error.code = MediaCacheErrorCode::CacheUnavailable;
        error.message = tr("媒体缓存运行时已停止");
        failPendingExports(error);
    }
    m_pending.clear();
    m_prefetches.clear();
    m_sessionRequests.clear();
    m_activeSessions.clear();

    if (m_thread)
    {
        if (m_thread->isRunning() && m_worker)
        {
            QMetaObject::invokeMethod(
                m_worker,
                &MediaCacheWorker::shutdown,
                Qt::BlockingQueuedConnection);
        }
        m_thread->quit();
        m_thread->wait();
        m_thread->deleteLater();
    }
    m_thread = nullptr;
    m_worker = nullptr;
    m_state = State::Stopped;
    m_diagnostics = {};
    publishHealth();
}

MediaCacheHealthSnapshot
MediaCacheGateway::healthSnapshot() const
{
    return MediaCacheHealthSnapshot{
        m_config.enabled,
        m_state != State::Stopped,
        m_state == State::Ready,
        m_pending.size() + m_prefetches.size() + m_exports.size(),
        m_activeSessions.size(),
        m_lastError,
        m_diagnostics};
}

bool MediaCacheGateway::isCacheEligible(
    const PlayableMedia& media) const
{
    if (media.sourceKind != MediaSourceKind::Http
        || !media.acceptsRanges
        || media.fileSize <= 0)
    {
        return false;
    }
    return sourceFor(media).isEligible();
}

void MediaCacheGateway::onWorkerInitialized(
    bool available,
    const QString& error)
{
    m_lastError = error;
    m_state = available
                  ? State::Ready
                  : State::Unavailable;
    if (available)
    {
        dispatchPending();
    }
    else
    {
        cancelPrefetch();
        MediaCacheError cacheError;
        cacheError.code = MediaCacheErrorCode::CacheUnavailable;
        cacheError.message = error.isEmpty()
            ? tr("媒体缓存不可用")
            : error;
        failPendingExports(cacheError);
        const QList<quint64> requestIds =
            m_pending.keys();
        for (const quint64 requestId : requestIds)
        {
            bypassPending(requestId);
        }
    }
    publishHealth();
}

void MediaCacheGateway::onMediaReady(
    quint64 requestId,
    const QString& cacheKey)
{
    auto exportRequest = m_exports.find(requestId);
    if (exportRequest != m_exports.end())
    {
        exportRequest->cacheKey = cacheKey;
        emit exportMediaOnWorker(
            requestId,
            cacheKey,
            exportRequest->destinationPath);
        return;
    }
    auto pending = m_pending.find(requestId);
    if (pending == m_pending.end())
    {
        auto prefetch = m_prefetches.find(requestId);
        if (prefetch != m_prefetches.end())
        {
            prefetch->cacheKey = cacheKey;
            prefetch->chunksDispatched = true;
            emit prefetchChunksOnWorker(
                requestId,
                cacheKey,
                2);
            return;
        }
        forgetIfUnreferenced(cacheKey);
        return;
    }
    pending->cacheKey = cacheKey;
    emit createLeaseOnWorker(
        requestId,
        pending->sessionId,
        cacheKey,
        QDateTime::currentMSecsSinceEpoch()
            + kPlaybackLeaseLifetimeMs);
}

void MediaCacheGateway::onPlaybackLeaseReady(
    quint64 requestId,
    quint64 sessionId,
    const QUrl& loopbackUrl)
{
    const auto pending = m_pending.find(requestId);
    if (pending == m_pending.end()
        || pending->sessionId != sessionId)
    {
        if (m_worker && sessionId != 0)
        {
            emit revokeSessionOnWorker(sessionId);
        }
        return;
    }
    if (!loopbackUrl.isValid())
    {
        if (m_worker)
        {
            emit revokeSessionOnWorker(sessionId);
        }
        bypassPending(requestId);
        publishHealth();
        return;
    }

    PlayableMedia rewritten =
        pending->originalMedia;
    const QString cacheKey = pending->cacheKey;
    rewritten.playbackUrl = loopbackUrl;
    m_pending.erase(pending);
    m_sessionRequests.remove(sessionId);
    m_activeSessions.insert(
        sessionId,
        cacheKey);
    emit leaseReady(sessionId, rewritten);
    publishHealth();
}

void MediaCacheGateway::onOfflinePlaybackLeaseReady(
    quint64 requestId,
    quint64 sessionId,
    const CacheEntrySummary& summary,
    const QUrl& loopbackUrl)
{
    const auto pending = m_pending.find(requestId);
    if (pending == m_pending.end()
        || pending->sessionId != sessionId
        || !pending->offline)
    {
        if (m_worker && sessionId != 0)
        {
            emit revokeSessionOnWorker(sessionId);
            emit forgetMediaOnWorker(summary.cacheKey);
        }
        return;
    }
    if (!loopbackUrl.isValid())
    {
        bypassPending(requestId);
        publishHealth();
        return;
    }

    PlayableMedia rewritten =
        pending->originalMedia;
    rewritten.sourceKind = MediaSourceKind::Http;
    rewritten.playbackUrl = loopbackUrl;
    rewritten.fileSize = summary.fileSize;
    rewritten.contentType = summary.contentType;
    rewritten.qualityProfile =
        summary.identity.qualityProfile;
    rewritten.versionTag =
        summary.identity.versionTag;
    rewritten.acceptsRanges = true;

    m_pending.erase(pending);
    m_sessionRequests.remove(sessionId);
    m_activeSessions.insert(
        sessionId,
        summary.cacheKey);
    ++m_diagnostics.fallbackCount;
    emit leaseReady(sessionId, rewritten);
    publishHealth();
}

void MediaCacheGateway::onWorkerRequestFailed(
    quint64 requestId,
    const MediaCacheError& cacheError)
{
    auto exportRequest = m_exports.find(requestId);
    if (exportRequest != m_exports.end())
    {
        const quint64 operationId = exportRequest->operationId;
        const QString cacheKey = exportRequest->cacheKey;
        m_exports.erase(exportRequest);
        m_exportOperations.remove(operationId);
        emit exportFailed(operationId, cacheError);
        forgetIfUnreferenced(cacheKey);
        publishHealth();
        return;
    }
    auto prefetch = m_prefetches.find(requestId);
    if (prefetch != m_prefetches.end())
    {
        const QString cacheKey = prefetch->cacheKey;
        m_prefetches.erase(prefetch);
        forgetIfUnreferenced(cacheKey);
        publishHealth();
        return;
    }
    if (!m_pending.contains(requestId))
    {
        return;
    }
    m_lastError = cacheError.message;
    bypassPending(requestId);
    publishHealth();
}

void MediaCacheGateway::onWorkerExportProgress(
    quint64 requestId,
    int currentChunk,
    int totalChunks)
{
    const auto pending = m_exports.constFind(requestId);
    if (pending != m_exports.cend())
    {
        emit exportProgress(pending->operationId, currentChunk, totalChunks);
    }
}

void MediaCacheGateway::onWorkerExportReady(
    quint64 requestId,
    const QString& destinationPath)
{
    const auto pending = m_exports.find(requestId);
    if (pending == m_exports.end())
    {
        return;
    }
    const quint64 operationId = pending->operationId;
    const QString cacheKey = pending->cacheKey;
    m_exports.erase(pending);
    m_exportOperations.remove(operationId);
    emit exportReady(operationId, destinationPath);
    forgetIfUnreferenced(cacheKey);
    publishHealth();
}

void MediaCacheGateway::onWorkerRequestCompleted(
    quint64 requestId)
{
    auto prefetch = m_prefetches.find(requestId);
    if (prefetch == m_prefetches.end())
    {
        return;
    }
    const QString cacheKey = prefetch->cacheKey;
    m_prefetches.erase(prefetch);
    forgetIfUnreferenced(cacheKey);
    publishHealth();
}

void MediaCacheGateway::onWorkerDiagnosticsChanged(
    const MediaCacheDiagnostics& diagnostics)
{
    const quint64 fallbackCount =
        m_diagnostics.fallbackCount;
    m_diagnostics = diagnostics;
    m_diagnostics.fallbackCount = fallbackCount;
    publishHealth();
}

CacheMediaSource MediaCacheGateway::sourceFor(
    const PlayableMedia& media) const
{
    CacheMediaSource source;
    source.identity = MediaCacheIdentity{
        media.mediaId.trimmed(),
        media.versionTag.trimmed(),
        media.qualityProfile.trimmed()};
    source.originUrl = media.playbackUrl;
    source.fileSize = media.fileSize;
    source.contentType = media.contentType;
    if (isStrongEtag(media.etag))
    {
        source.strongEtag = media.etag.trimmed();
    }
    source.lastModified = media.lastModified.trimmed();
    source.requestContext = media.requestContext;
    return source;
}

void MediaCacheGateway::dispatchPending()
{
    if (m_state != State::Ready)
    {
        return;
    }
    for (auto pending = m_pending.begin();
         pending != m_pending.end();
         ++pending)
    {
        if (pending->ensureDispatched)
        {
            continue;
        }
        pending->ensureDispatched = true;
        if (pending->offline)
        {
            emit createOfflineLeaseOnWorker(
                pending->requestId,
                pending->sessionId,
                pending->originalMedia.mediaId,
                pending->originalMedia.qualityProfile,
                QDateTime::currentMSecsSinceEpoch()
                    + kPlaybackLeaseLifetimeMs);
        }
        else
        {
            emit ensureMediaOnWorker(
                pending->requestId,
                sourceFor(pending->originalMedia));
        }
    }
    for (auto prefetch = m_prefetches.begin();
         prefetch != m_prefetches.end();
         ++prefetch)
    {
        if (prefetch->ensureDispatched)
        {
            continue;
        }
        prefetch->ensureDispatched = true;
        emit ensureMediaOnWorker(
            prefetch->requestId,
            sourceFor(prefetch->media));
    }
    for (auto exportRequest = m_exports.begin();
         exportRequest != m_exports.end();
         ++exportRequest)
    {
        if (exportRequest->ensureDispatched)
        {
            continue;
        }
        exportRequest->ensureDispatched = true;
        emit ensureMediaOnWorker(
            exportRequest->requestId,
            sourceFor(exportRequest->media));
    }
}

void MediaCacheGateway::bypassPending(
    quint64 requestId)
{
    const auto pending = m_pending.find(requestId);
    if (pending == m_pending.end())
    {
        return;
    }
    const quint64 sessionId = pending->sessionId;
    const QString cacheKey = pending->cacheKey;
    const bool offline = pending->offline;
    const PlayableMedia media =
        pending->originalMedia;
    m_pending.erase(pending);
    m_sessionRequests.remove(sessionId);
    if (offline)
    {
        emit offlineLeaseUnavailable(
            sessionId,
            MediaCacheError{
                MediaCacheErrorCode::CacheUnavailable,
                m_lastError.isEmpty()
                    ? QStringLiteral(
                          "没有可离线播放的完整缓存。")
                    : m_lastError,
                true});
    }
    else
    {
        emit leaseBypassed(sessionId, media);
    }
    forgetIfUnreferenced(cacheKey);
}

void MediaCacheGateway::failPendingExports(
    const MediaCacheError& error)
{
    const QList<PendingExport> exports = m_exports.values();
    m_exports.clear();
    m_exportOperations.clear();
    for (const PendingExport& pending : exports)
    {
        if (pending.ensureDispatched && m_worker)
        {
            emit cancelRequestOnWorker(pending.requestId);
        }
        emit exportFailed(pending.operationId, error);
        forgetIfUnreferenced(pending.cacheKey);
    }
}

void MediaCacheGateway::forgetIfUnreferenced(
    const QString& cacheKey)
{
    if (cacheKey.isEmpty()
        || m_activeSessions.values().contains(cacheKey))
    {
        return;
    }
    for (const PendingLease& pending :
         std::as_const(m_pending))
    {
        const QString pendingKey =
            pending.cacheKey.isEmpty()
                ? MediaCacheKey::fromIdentity(
                      sourceFor(
                          pending.originalMedia)
                          .identity)
                : pending.cacheKey;
        if (pendingKey == cacheKey)
        {
            return;
        }
    }
    for (const PendingPrefetch& prefetch :
         std::as_const(m_prefetches))
    {
        const QString prefetchKey =
            prefetch.cacheKey.isEmpty()
                ? MediaCacheKey::fromIdentity(
                      sourceFor(prefetch.media).identity)
                : prefetch.cacheKey;
        if (prefetchKey == cacheKey)
        {
            return;
        }
    }
    for (const PendingExport& exportRequest : std::as_const(m_exports))
    {
        const QString exportKey = exportRequest.cacheKey.isEmpty()
            ? MediaCacheKey::fromIdentity(sourceFor(exportRequest.media).identity)
            : exportRequest.cacheKey;
        if (exportKey == cacheKey)
        {
            return;
        }
    }
    if (m_worker)
    {
        emit forgetMediaOnWorker(cacheKey);
    }
}

void MediaCacheGateway::publishHealth()
{
    emit healthChanged(healthSnapshot());
}

quint64 MediaCacheGateway::nextRequestId()
{
    quint64 requestId = m_nextRequestId++;
    if (requestId == 0
        || requestId >= (quint64(1) << 63))
    {
        m_nextRequestId = 1;
        requestId = m_nextRequestId++;
    }
    return requestId;
}
