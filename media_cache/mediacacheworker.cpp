#include "media_cache/mediacacheworker.h"

#include "media_cache/cacheindex.h"
#include "media_cache/cachejanitor.h"
#include "media_cache/cachemanifest.h"
#include "media_cache/chunklayout.h"
#include "media_cache/diskchunkstore.h"
#include "media_cache/loopbackstreamserver.h"
#include "media_cache/mediacachekey.h"
#include "media_cache/memorychunkcache.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QTemporaryFile>
#include "../task_core/transferlimits.h"
#include <QTimer>

#include <algorithm>
#include <utility>

namespace
{
constexpr qsizetype kMaximumActiveFetches = 3;


int priorityValue(CacheRequestPriority priority)
{
    return static_cast<int>(priority);
}
}

MediaCacheWorker::MediaCacheWorker(QObject* parent)
    : QObject(parent)
{
    qRegisterMetaType<MediaCacheConfig>();
    qRegisterMetaType<CacheMediaSource>();
    qRegisterMetaType<CacheRequestPriority>();
    qRegisterMetaType<CacheChunkLevel>();
    qRegisterMetaType<MediaCacheError>();
    qRegisterMetaType<CacheEntrySummary>();
    qRegisterMetaType<ChunkKey>();
    qRegisterMetaType<ByteSpan>();
    qRegisterMetaType<QVector<qint64>>();
    qRegisterMetaType<MediaCacheDiagnostics>();
}

MediaCacheWorker::~MediaCacheWorker()
{
    shutdown();
}

void MediaCacheWorker::initialize(
    const MediaCacheConfig& config)
{
    shutdown();
    m_config = config.normalized();
    if (!m_config.enabled)
    {
        emit initialized(false, QString());
        return;
    }

    m_memory = std::make_unique<MemoryChunkCache>(
        m_config.memoryLimitBytes);
    m_disk = std::make_unique<DiskChunkStore>(
        m_config.rootPath);
    m_index = std::make_unique<CacheIndex>(
        m_config.rootPath);
    m_fetcher = std::make_unique<RemoteRangeFetcher>(
        m_config.maxMergedFetchBytes);
    m_loopback =
        std::make_unique<LoopbackStreamServer>();
    connect(m_fetcher.get(), &RemoteRangeFetcher::fetchProgress,
            this, &MediaCacheWorker::onFetchProgress);
    connect(m_fetcher.get(),
            &RemoteRangeFetcher::fetchSucceeded,
            this,
            &MediaCacheWorker::onFetchSucceeded);
    connect(m_fetcher.get(),
            &RemoteRangeFetcher::fetchFailed,
            this,
            &MediaCacheWorker::onFetchFailed);
    connect(m_loopback.get(),
            &LoopbackStreamServer::chunksRequested,
            this,
            &MediaCacheWorker::requestChunks,
            Qt::QueuedConnection);
    connect(m_loopback.get(),
            &LoopbackStreamServer::chunkRequestCancelled,
            this,
            &MediaCacheWorker::cancelRequest,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheWorker::chunkReady,
            m_loopback.get(),
            &LoopbackStreamServer::acceptChunk,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheWorker::requestCompleted,
            m_loopback.get(),
            &LoopbackStreamServer::completeChunkRequest,
            Qt::QueuedConnection);
    connect(this,
            &MediaCacheWorker::requestFailed,
            m_loopback.get(),
            &LoopbackStreamServer::failChunkRequest,
            Qt::QueuedConnection);

    QString storageError;
    if (!m_disk->initialize(&storageError))
    {
        resetStorage();
        emit initialized(false, storageError);
        return;
    }
    m_disk->discardInterruptedParts();

    const QVector<CacheManifest> manifests =
        m_disk->scanManifests();
    QVector<CacheEntrySummary> summaries;
    summaries.reserve(manifests.size());
    for (const CacheManifest& manifest : manifests)
    {
        summaries.append(
            manifest.summary(
                m_disk->manifestRelativePath(
                    manifest.cacheKey())));
    }

    if (!m_index->open(&storageError))
    {
        if (!m_index->isolateAndRebuild(
                summaries,
                &storageError))
        {
            resetStorage();
            emit initialized(false, storageError);
            return;
        }
    }
    else if (!m_index->rebuild(
                 summaries,
                 &storageError))
    {
        if (!m_index->isolateAndRebuild(
                summaries,
                &storageError))
        {
            resetStorage();
            emit initialized(false, storageError);
            return;
        }
    }

    if (!m_loopback->start(&storageError))
    {
        resetStorage();
        emit initialized(false, storageError);
        return;
    }

    m_janitor = std::make_unique<CacheJanitor>(
        m_config,
        m_disk.get(),
        m_index.get());
    connect(m_janitor.get(),
            &CacheJanitor::diagnostic,
            this,
            [this](const QString& stage,
                   const QString& cacheKey,
                   const QString& detail) {
                emit cacheDiagnostic(
                    stage,
                    cacheKey,
                    -1,
                    detail);
            });
    connect(m_janitor.get(),
            &CacheJanitor::entryEvicted,
            this,
            [this](const QString& cacheKey,
                   qint64 storedBytes) {
                if (m_memory)
                {
                    m_memory->removeEntry(cacheKey);
                }
                m_diagnostics.evictedBytes +=
                    static_cast<quint64>(
                        qMax<qint64>(0, storedBytes));
                publishDiagnostics();
            });
    updateJanitorProtection();
    m_janitor->start();
    m_initialized = true;
    emit initialized(true, QString());
}

void MediaCacheWorker::shutdown()
{
    m_initialized = false;
    if (m_fetcher)
    {
        disconnect(m_fetcher.get(),
                   nullptr,
                   this,
                   nullptr);
        m_fetcher->cancelAll();
    }

    const QList<quint64> requests =
        m_requests.keys();
    for (const quint64 requestId : requests)
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::Cancelled,
                QStringLiteral("缓存请求已取消。")));
    }
    const auto assemblies = m_assemblies.keys();
    for (const quint64 requestId : assemblies)
        failExportAssembly(requestId, error(MediaCacheErrorCode::Cancelled,
            QStringLiteral("下载已取消。"), false));
    resetStorage();
}

void MediaCacheWorker::ensureMedia(
    quint64 requestId,
    const CacheMediaSource& source)
{
    if (!m_initialized || !m_disk || !m_index)
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::NotInitialized,
                QStringLiteral("媒体缓存尚未初始化。")));
        return;
    }
    if (requestId == 0 || !source.isEligible())
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::InvalidRequest,
                QStringLiteral("媒体不满足分片缓存条件。"),
                false));
        return;
    }

    const QString cacheKey =
        MediaCacheKey::fromIdentity(source.identity);
    CacheManifest manifest;
    QString storageError;
    const QString profile = source.identity.qualityProfile;
    const bool compactAudio = profile == QStringLiteral("speech-saver")
        || profile == QStringLiteral("data-saver") || profile == QStringLiteral("balanced");
    if (!m_disk->createManifest(
            source.identity,
            source.fileSize,
            source.contentType,
            compactAudio ? qMin<qint64>(m_config.chunkSizeBytes, 32 * 1024) : m_config.chunkSizeBytes,
            &manifest,
            &storageError))
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                storageError));
        return;
    }

    m_sources.insert(cacheKey, source);
    updateJanitorProtection();
    persistIndex(manifest);
    emit mediaReady(requestId, cacheKey);
}

void MediaCacheWorker::requestChunks(
    quint64 requestId,
    const QString& cacheKey,
    const QVector<qint64>& chunkIndices,
    CacheRequestPriority priority)
{
    if (!m_initialized
        || !m_memory
        || !m_disk
        || (!m_sources.contains(cacheKey)
            && !m_offlineCacheKeys.contains(cacheKey)))
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::NotInitialized,
                QStringLiteral(
                    "缓存媒体尚未注册。")));
        return;
    }
    if (requestId == 0
        || chunkIndices.isEmpty()
        || m_requests.contains(requestId))
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::InvalidRequest,
                QStringLiteral("缓存分片请求无效。"),
                false));
        return;
    }

    CacheManifest manifest;
    QString storageError;
    if (!m_disk->loadManifest(
            cacheKey,
            &manifest,
            &storageError))
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                storageError));
        return;
    }
    const ChunkLayout layout(
        manifest.fileSize(),
        manifest.chunkSize());

    QSet<qint64> uniqueIndices;
    for (const qint64 chunkIndex : chunkIndices)
    {
        if (chunkIndex < 0
            || chunkIndex >= layout.chunkCount())
        {
            emit requestFailed(
                requestId,
                error(
                    MediaCacheErrorCode::InvalidRequest,
                    QStringLiteral(
                        "缓存分片索引越界。"),
                    false));
            return;
        }
        uniqueIndices.insert(chunkIndex);
    }

    RequestState state;
    state.priority = priority;
    for (const qint64 chunkIndex : uniqueIndices)
    {
        state.pendingChunks.insert(
            ChunkKey{cacheKey, chunkIndex});
    }
    m_requests.insert(requestId, state);

    QVector<qint64> missingChunks;
    for (const qint64 chunkIndex : uniqueIndices)
    {
        const ChunkKey key{cacheKey, chunkIndex};
        m_waiters[key].insert(requestId);
        QByteArray bytes;
        if (m_memory->get(key, &bytes))
        {
            ++m_diagnostics.memoryHits;
            m_diagnostics.bytesFromMemory +=
                static_cast<quint64>(bytes.size());
            publishDiagnostics();
            fulfillChunk(
                key,
                bytes,
                CacheChunkLevel::Memory);
            continue;
        }

        const DiskChunkReadResult diskResult =
            m_disk->readVerifiedChunk(
                cacheKey,
                chunkIndex);
        if (diskResult.status == DiskChunkReadStatus::Hit)
        {
            ++m_diagnostics.diskHits;
            m_diagnostics.bytesFromDisk +=
                static_cast<quint64>(
                    diskResult.bytes.size());
            publishDiagnostics();
            m_memory->put(key, diskResult.bytes);
            fulfillChunk(
                key,
                diskResult.bytes,
                CacheChunkLevel::Disk);
            continue;
        }
        if (diskResult.status
            == DiskChunkReadStatus::Corrupt)
        {
            ++m_diagnostics.checksumFailures;
            publishDiagnostics();
            emit cacheDiagnostic(
                QStringLiteral("disk-read"),
                cacheKey,
                chunkIndex,
                diskResult.error);
        }

        if (!m_sources.contains(cacheKey))
        {
            failRequest(
                requestId,
                error(
                    MediaCacheErrorCode::CacheUnavailable,
                    QStringLiteral(
                        "离线缓存分片损坏或缺失。"),
                    false));
            cancelOrphanedGroups();
            return;
        }
        const auto group =
            m_chunkGroups.constFind(key);
        if (group != m_chunkGroups.cend())
        {
            ++m_diagnostics.deduplicatedFetches;
            publishDiagnostics();
            elevateFetchGroup(*group, priority);
        }
        else
        {
            missingChunks.append(chunkIndex);
        }
    }

    if (!missingChunks.isEmpty())
    {
        enqueueFetchGroups(
            cacheKey,
            missingChunks,
            priority);
    }
    pumpFetchQueue();
}

void MediaCacheWorker::cancelRequest(quint64 requestId)
{
    if (m_assemblies.contains(requestId))
    {
        failExportAssembly(requestId, error(MediaCacheErrorCode::Cancelled,
            QStringLiteral("下载已取消。"), false));
        return;
    }
    if (!m_requests.contains(requestId))
    {
        return;
    }
    failRequest(
        requestId,
        error(
            MediaCacheErrorCode::Cancelled,
            QStringLiteral("缓存请求已取消。")));
    cancelOrphanedGroups();
}

void MediaCacheWorker::prefetchFirstChunks(
    quint64 requestId,
    const QString& cacheKey,
    qsizetype maximumChunkCount)
{
    if (!m_initialized
        || maximumChunkCount <= 0)
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::InvalidRequest,
                QStringLiteral("预取请求无效。"),
                false));
        return;
    }

    CacheManifest manifest;
    QString storageError;
    if (!m_disk->loadManifest(
            cacheKey,
            &manifest,
            &storageError))
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                storageError));
        return;
    }

    const qsizetype count =
        qMin<qsizetype>(
            maximumChunkCount,
            static_cast<qsizetype>(
                manifest.chunkCount()));
    QVector<qint64> indices;
    indices.reserve(count);
    for (qsizetype index = 0; index < count; ++index)
    {
        indices.append(static_cast<qint64>(index));
    }
    requestChunks(
        requestId,
        cacheKey,
        indices,
        CacheRequestPriority::Prefetch);
}

void MediaCacheWorker::exportCompleteMedia(
    quint64 requestId,
    const QString& cacheKey,
    const QString& destinationPath)
{
    if (!m_initialized || !m_disk || requestId == 0
        || cacheKey.isEmpty() || destinationPath.trimmed().isEmpty())
    {
        emit requestFailed(
            requestId,
            error(MediaCacheErrorCode::InvalidRequest,
                  QStringLiteral("缓存导出请求无效。"), false));
        return;
    }
    CacheManifest manifest;
    QString storageError;
    if (!m_disk->loadManifest(cacheKey, &manifest, &storageError))
    {
        emit requestFailed(
            requestId,
            error(MediaCacheErrorCode::CacheUnavailable, storageError.isEmpty()
                ? QStringLiteral("缓存分片尚未完整下载。") : storageError));
        return;
    }
    if (!QDir().mkpath(QFileInfo(destinationPath).absolutePath()))
    {
        emit requestFailed(
            requestId,
            error(MediaCacheErrorCode::CacheUnavailable,
                  QStringLiteral("无法创建下载目标目录。"), false));
        return;
    }

    ExportState state;
    state.cacheKey = cacheKey;
    state.destinationPath = destinationPath;
    state.totalChunks = static_cast<int>(manifest.chunkCount());
    m_exports.insert(requestId, state);
    m_offlineCacheKeys.insert(cacheKey);
    updateJanitorProtection();

    QVector<qint64> indices;
    indices.reserve(state.totalChunks);
    for (qint64 index = 0; index < manifest.chunkCount(); ++index)
    {
        indices.append(index);
    }
    requestChunks(requestId, cacheKey, indices, CacheRequestPriority::Prefetch);
}

void MediaCacheWorker::forgetMedia(
    const QString& cacheKey)
{
    m_sources.remove(cacheKey);
    m_offlineCacheKeys.remove(cacheKey);
    updateJanitorProtection();
    if (m_janitor)
    {
        m_janitor->scheduleQuotaCheck();
    }
}

void MediaCacheWorker::createPlaybackLease(
    quint64 requestId,
    quint64 sessionId,
    const QString& cacheKey,
    qint64 expiresUtcMs)
{
    if (!m_initialized
        || !m_loopback
        || !m_sources.contains(cacheKey))
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::NotInitialized,
                QStringLiteral(
                    "无法为缓存媒体创建播放租约。")));
        return;
    }

    CacheManifest manifest;
    QString storageError;
    if (!m_disk->loadManifest(
            cacheKey,
            &manifest,
            &storageError))
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                storageError));
        return;
    }
    const QUrl url = m_loopback->createLease(
        sessionId,
        cacheKey,
        manifest.fileSize(),
        manifest.chunkSize(),
        manifest.contentType(),
        expiresUtcMs);
    if (!url.isValid())
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                QStringLiteral(
                    "无法签发本机播放地址。")));
        return;
    }
    emit playbackLeaseReady(
        requestId,
        sessionId,
        url);
}

void MediaCacheWorker::createOfflinePlaybackLease(
    quint64 requestId,
    quint64 sessionId,
    const QString& mediaId,
    const QString& qualityProfile,
    qint64 expiresUtcMs)
{
    if (!m_initialized
        || !m_index
        || !m_disk
        || !m_loopback
        || requestId == 0
        || sessionId == 0
        || mediaId.trimmed().isEmpty())
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::NotInitialized,
                QStringLiteral(
                    "无法查询离线媒体缓存。")));
        return;
    }

    CacheEntrySummary summary;
    bool found = false;
    QString lookupError;
    if (!m_index->findLatestComplete(
            mediaId.trimmed(),
            qualityProfile.trimmed(),
            &summary,
            &found,
            &lookupError))
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                lookupError));
        return;
    }
    if (!found)
    {
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                QStringLiteral(
                    "没有可离线播放的完整缓存。")));
        return;
    }

    CacheManifest manifest;
    if (!m_disk->validateCompleteEntry(
            summary.cacheKey,
            &manifest,
            &lookupError))
    {
        m_index->remove(summary.cacheKey, nullptr);
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                lookupError,
                false));
        return;
    }

    m_offlineCacheKeys.insert(summary.cacheKey);
    updateJanitorProtection();
    const QUrl url = m_loopback->createLease(
        sessionId,
        summary.cacheKey,
        manifest.fileSize(),
        manifest.chunkSize(),
        manifest.contentType(),
        expiresUtcMs);
    if (!url.isValid())
    {
        m_offlineCacheKeys.remove(summary.cacheKey);
        updateJanitorProtection();
        emit requestFailed(
            requestId,
            error(
                MediaCacheErrorCode::CacheUnavailable,
                QStringLiteral(
                    "无法签发离线播放地址。")));
        return;
    }
    emit offlinePlaybackLeaseReady(
        requestId,
        sessionId,
        summary,
        url);
}

void MediaCacheWorker::revokeSession(quint64 sessionId)
{
    if (m_loopback)
    {
        m_loopback->revokeSession(sessionId);
    }
}

void MediaCacheWorker::onFetchSucceeded(
    quint64 fetchId,
    const ByteSpan& range,
    const QByteArray& bytes)
{
    acceptFetchBytes(fetchId, range, bytes, true);
}

void MediaCacheWorker::onFetchProgress(quint64 fetchId, const ByteSpan& range,
                                       const QByteArray& bytes)
{
    acceptFetchBytes(fetchId, range, bytes, false);
}

void MediaCacheWorker::acceptFetchBytes(quint64 fetchId, const ByteSpan& range,
                                        const QByteArray& bytes, bool complete)
{
    const auto groupIterator =
        m_groups.constFind(fetchId);
    if (groupIterator == m_groups.cend())
    {
        return;
    }
    const FetchGroup group = *groupIterator;
    m_diagnostics.bytesFromNetwork +=
        static_cast<quint64>(qMax<qint64>(0, bytes.size() - group.receivedBytes));
    m_groups[fetchId].receivedBytes = bytes.size();

    if (range.start != group.range.start
        || range.end != group.range.end
        || bytes.size() > group.range.length()
        || (complete && bytes.size() != group.range.length()))
    {
        removeGroup(fetchId);
        const MediaCacheError invalid = error(
            MediaCacheErrorCode::InvalidResponse,
            QStringLiteral(
                "远端分片结果与请求不一致。"),
            false);
        QSet<quint64> affected;
        for (const qint64 chunkIndex : group.chunkIndices)
        {
            if (group.deliveredChunks.contains(chunkIndex)) continue;
            affected.unite(
                m_waiters.value(
                    ChunkKey{
                        group.cacheKey,
                        chunkIndex}));
        }
        for (const quint64 requestId : affected)
        {
            failRequest(requestId, invalid);
        }
        cancelOrphanedGroups();
        pumpFetchQueue();
        return;
    }
    if (group.transferClock.isValid() && group.priority >= CacheRequestPriority::Playback)
    {
        const qint64 elapsed = group.transferClock.elapsed();
        if (group.lastSampleBytes < 0)
        {
            // Ignore the first TCP burst; counting it as sustained capacity overestimates weak links.
            m_groups[fetchId].lastSampleMs = elapsed;
            m_groups[fetchId].lastSampleBytes = bytes.size();
        }
        else if (bytes.size() > group.lastSampleBytes && elapsed - group.lastSampleMs >= 250
            && (complete || elapsed - group.lastSampleMs >= 1000))
        {
            m_groups[fetchId].lastSampleMs = elapsed;
            m_groups[fetchId].lastSampleBytes = bytes.size();
            emit playbackThroughputMeasured(group.cacheKey,
                static_cast<int>(qBound<qint64>(1LL,
                    (bytes.size() - group.lastSampleBytes) * 8LL / (elapsed - group.lastSampleMs), 1000000LL)));
        }
    }
    if (complete) removeGroup(fetchId);

    const ChunkLayout layout(
        group.fileSize, group.chunkSize);

    bool delivered = false;
    for (const qint64 chunkIndex : group.chunkIndices)
    {
        if (group.deliveredChunks.contains(chunkIndex)) continue;
        const ByteSpan span = layout.chunkSpan(chunkIndex);
        const qint64 sourceOffset =
            span.start - group.range.start;
        if (sourceOffset + span.length() > bytes.size()) continue;
        delivered = true;
        const QByteArray chunkBytes =
            bytes.mid(
                static_cast<qsizetype>(sourceOffset),
                static_cast<qsizetype>(span.length()));
        const ChunkKey key{
            group.cacheKey,
            chunkIndex};

        CacheManifest updated;
        QString commitError;
        if (m_disk->commitChunk(
                group.cacheKey,
                chunkIndex,
                chunkBytes,
                &updated,
                &commitError))
        {
            persistIndex(updated);
        }
        else
        {
            emit cacheDiagnostic(
                QStringLiteral("disk-commit"),
                group.cacheKey,
                chunkIndex,
                commitError);
        }
        m_memory->put(key, chunkBytes);
        if (m_chunkGroups.value(key) == fetchId) m_chunkGroups.remove(key);
        if (!complete && m_groups.contains(fetchId))
            m_groups[fetchId].deliveredChunks.insert(chunkIndex);
        fulfillChunk(
            key,
            chunkBytes,
            CacheChunkLevel::Network);
    }

    if (delivered || complete) publishDiagnostics();
    if (complete) pumpFetchQueue();
}

void MediaCacheWorker::onFetchFailed(
    quint64 fetchId,
    const RemoteRangeError& remoteError)
{
    const auto groupIterator =
        m_groups.constFind(fetchId);
    if (groupIterator == m_groups.cend())
    {
        return;
    }
    const FetchGroup group = *groupIterator;

    QSet<quint64> affected;
    for (const qint64 chunkIndex : group.chunkIndices)
    {
        if (group.deliveredChunks.contains(chunkIndex)) continue;
        affected.unite(
            m_waiters.value(
                ChunkKey{group.cacheKey, chunkIndex}));
    }
    removeGroup(fetchId);

    const MediaCacheError mapped =
        mapRemoteError(remoteError);
    for (const quint64 requestId : affected)
    {
        failRequest(requestId, mapped);
    }
    cancelOrphanedGroups();
    pumpFetchQueue();
}

void MediaCacheWorker::resetStorage()
{
    m_initialized = false;
    if (m_janitor)
    {
        m_janitor->stop();
    }
    m_janitor.reset();
    m_sources.clear();
    m_offlineCacheKeys.clear();
    m_exports.clear();
    m_assemblies.clear();
    m_requests.clear();
    m_waiters.clear();
    m_chunkGroups.clear();
    m_groups.clear();
    m_pendingGroups.clear();
    m_activeGroups.clear();
    m_nextFetchId = 1;
    m_diagnostics = {};
    if (m_loopback)
    {
        m_loopback->stop();
    }
    m_loopback.reset();
    m_fetcher.reset();
    if (m_index)
    {
        m_index->close(nullptr);
    }
    m_index.reset();
    m_disk.reset();
    m_memory.reset();
}

void MediaCacheWorker::fulfillChunk(
    const ChunkKey& key,
    const QByteArray& bytes,
    CacheChunkLevel level)
{
    const QSet<quint64> waiters =
        m_waiters.take(key);
    for (const quint64 requestId : waiters)
    {
        auto request = m_requests.find(requestId);
        if (request == m_requests.end())
        {
            continue;
        }
        emit chunkReady(
            requestId,
            key,
            bytes,
            level);
        auto exportState = m_exports.find(requestId);
        if (exportState != m_exports.end())
        {
            ++exportState->completedChunks;
            emit exportProgress(
                requestId,
                exportState->completedChunks,
                exportState->totalChunks);
        }
        request->pendingChunks.remove(key);
        if (request->pendingChunks.isEmpty())
        {
            m_requests.erase(request);
            if (m_exports.contains(requestId))
            {
                finalizeExport(requestId);
            }
            else
            {
                emit requestCompleted(requestId);
            }
        }
    }
}

void MediaCacheWorker::failRequest(
    quint64 requestId,
    const MediaCacheError& cacheError)
{
    const auto exportState = m_exports.take(requestId);
    if (!exportState.cacheKey.isEmpty())
    {
        m_offlineCacheKeys.remove(exportState.cacheKey);
        updateJanitorProtection();
    }
    const auto request = m_requests.find(requestId);
    if (request == m_requests.end())
    {
        return;
    }
    const QSet<ChunkKey> pending =
        request->pendingChunks;
    m_requests.erase(request);
    for (const ChunkKey& key : pending)
    {
        auto waiters = m_waiters.find(key);
        if (waiters == m_waiters.end())
        {
            continue;
        }
        waiters->remove(requestId);
        if (waiters->isEmpty())
        {
            m_waiters.erase(waiters);
        }
    }
    emit requestFailed(requestId, cacheError);
}

void MediaCacheWorker::finalizeExport(quint64 requestId)
{
    const ExportState state = m_exports.take(requestId);
    if (state.cacheKey.isEmpty() || !m_disk)
    {
        emit requestFailed(
            requestId,
            error(MediaCacheErrorCode::CacheUnavailable,
                  QStringLiteral("缓存导出状态已丢失。"), false));
        return;
    }
    CacheManifest manifest;
    QString storageError;
    if (!m_disk->loadManifest(state.cacheKey, &manifest, &storageError)
        || !manifest.isComplete() || manifest.storedBytes() != manifest.fileSize())
    {
        m_offlineCacheKeys.remove(state.cacheKey);
        updateJanitorProtection();
        emit requestFailed(
            requestId,
            error(MediaCacheErrorCode::CacheUnavailable, storageError.isEmpty()
                ? QStringLiteral("缓存分片尚未完整下载。") : storageError));
        return;
    }
    auto output = std::make_shared<QTemporaryFile>(state.destinationPath + QStringLiteral(".XXXXXX.part"));
    if (!output->open())
    {
        m_offlineCacheKeys.remove(state.cacheKey);
        updateJanitorProtection();
        emit requestFailed(
            requestId,
            error(MediaCacheErrorCode::CacheUnavailable,
                  output->errorString(), false));
        return;
    }
    ExportAssembly assembly;
    assembly.cacheKey = state.cacheKey;
    assembly.destinationPath = state.destinationPath;
    assembly.output = std::move(output);
    assembly.totalChunks = manifest.chunkCount();
    assembly.expectedBytes = manifest.fileSize();
    m_assemblies.insert(requestId, std::move(assembly));
    QTimer::singleShot(0, this, [this, requestId]() { continueExport(requestId); });
}

void MediaCacheWorker::continueExport(quint64 requestId)
{
    auto found = m_assemblies.find(requestId);
    if (found == m_assemblies.end() || !m_disk) return;
    if (found->nextChunk < found->totalChunks)
    {
        const DiskChunkReadResult chunk = m_disk->readVerifiedChunk(found->cacheKey, found->nextChunk);
        if (chunk.status != DiskChunkReadStatus::Hit
            || found->output->write(chunk.bytes) != chunk.bytes.size())
        {
            failExportAssembly(requestId, error(MediaCacheErrorCode::CacheUnavailable,
                chunk.error.isEmpty() ? found->output->errorString() : chunk.error, false));
            return;
        }
        found->writtenBytes += chunk.bytes.size();
        ++found->nextChunk;
        // Yield to loopback reads, incoming network data and cancellation between chunks.
        QTimer::singleShot(0, this, [this, requestId]() { continueExport(requestId); });
        return;
    }
    if (found->writtenBytes != found->expectedBytes || !found->output->flush()
        || !found->output->rename(found->destinationPath))
    {
        failExportAssembly(requestId, error(MediaCacheErrorCode::CacheUnavailable,
            found->output->errorString().isEmpty() ? QStringLiteral("下载文件长度不一致。")
                                                 : found->output->errorString(), false));
        return;
    }
    found->output->setAutoRemove(false);
    const ExportAssembly state = m_assemblies.take(requestId);
    m_offlineCacheKeys.remove(state.cacheKey);
    updateJanitorProtection();
    emit exportReady(requestId, state.destinationPath);
    emit requestCompleted(requestId);
}

void MediaCacheWorker::failExportAssembly(quint64 requestId, const MediaCacheError& failure)
{
    const auto assembly = m_assemblies.take(requestId);
    if (!assembly.output) return;
    assembly.output->close();
    m_offlineCacheKeys.remove(assembly.cacheKey);
    updateJanitorProtection();
    emit requestFailed(requestId, failure);
}

void MediaCacheWorker::enqueueFetchGroups(
    const QString& cacheKey,
    const QVector<qint64>& missingChunks,
    CacheRequestPriority priority)
{
    const CacheMediaSource source =
        m_sources.value(cacheKey);
    CacheManifest manifest;
    if (!m_disk->loadManifest(
            cacheKey,
            &manifest,
            nullptr))
    {
        return;
    }
    const ChunkLayout layout(
        source.fileSize,
        manifest.chunkSize());
    const QVector<ByteSpan> spans =
        layout.mergedFetchSpans(
            missingChunks,
            m_config.maxMergedFetchBytes);

    for (const ByteSpan& span : spans)
    {
        FetchGroup group;
        group.fetchId = m_nextFetchId++;
        group.cacheKey = cacheKey;
        group.range = span;
        group.fileSize = source.fileSize;
        group.chunkSize = manifest.chunkSize();
        group.priority = priority;
        for (const qint64 chunkIndex : missingChunks)
        {
            const ByteSpan chunkSpan =
                layout.chunkSpan(chunkIndex);
            if (chunkSpan.start >= span.start
                && chunkSpan.end <= span.end)
            {
                group.chunkIndices.append(chunkIndex);
                m_chunkGroups.insert(
                    ChunkKey{cacheKey, chunkIndex},
                    group.fetchId);
            }
        }
        if (!group.chunkIndices.isEmpty())
        {
            m_groups.insert(group.fetchId, group);
            m_pendingGroups.append(group.fetchId);
        }
    }
}

void MediaCacheWorker::elevateFetchGroup(
    quint64 fetchId,
    CacheRequestPriority priority)
{
    auto group = m_groups.find(fetchId);
    if (group != m_groups.end()
        && priorityValue(priority)
               > priorityValue(group->priority))
    {
        group->priority = priority;
    }
}

void MediaCacheWorker::pumpFetchQueue()
{
    if (!m_fetcher || !m_initialized)
    {
        return;
    }

    while (m_activeGroups.size()
           < kMaximumActiveFetches)
    {
        qsizetype activePrefetches = 0;
        for (const quint64 fetchId : m_activeGroups)
        {
            const auto group =
                m_groups.constFind(fetchId);
            if (group != m_groups.cend()
                && group->priority
                       == CacheRequestPriority::Prefetch)
            {
                ++activePrefetches;
            }
        }

        // Leave a slot for foreground playback. Pace background range starts
        // instead of sleeping on the shared playback/cache event loop.
        const int limit = TransferLimits::downloadKiB.load();
        const qint64 delay = limit && m_backgroundClock.isValid()
            ? m_backgroundDelayMs - m_backgroundClock.elapsed() : 0;
        if (delay > 0 && !m_wakePending && !m_pendingGroups.isEmpty())
        {
            m_wakePending = true;
            QTimer::singleShot(int(qMin<qint64>(delay, 500)), this, [this]() {
                m_wakePending = false;
                pumpFetchQueue();
            });
        }
        qsizetype selectedPosition = -1;
        int selectedPriority = -1;
        for (qsizetype position = 0;
             position < m_pendingGroups.size();
             ++position)
        {
            const auto group =
                m_groups.constFind(
                    m_pendingGroups.at(position));
            if (group == m_groups.cend())
            {
                continue;
            }
            if (group->priority
                    == CacheRequestPriority::Prefetch
                && (delay > 0 || activePrefetches >= qBound(1, TransferLimits::downloadSlots.load(), 2)))
            {
                continue;
            }
            const int candidate =
                priorityValue(group->priority);
            if (candidate > selectedPriority)
            {
                selectedPriority = candidate;
                selectedPosition = position;
            }
        }
        if (selectedPosition < 0)
        {
            return;
        }

        const quint64 fetchId =
            m_pendingGroups.takeAt(selectedPosition);
        auto group = m_groups.find(fetchId);
        if (group == m_groups.end())
        {
            continue;
        }
        if (!groupHasWaiters(*group))
        {
            removeGroup(fetchId);
            continue;
        }

        const CacheMediaSource source =
            m_sources.value(group->cacheKey);
        if (group->priority == CacheRequestPriority::Prefetch && limit > 0)
        {
            m_backgroundClock.start();
            m_backgroundDelayMs = group->range.length() * 1000 / (limit * 1024LL);
        }
        group->active = true;
        group->transferClock.start();
        m_activeGroups.insert(fetchId);
        ++m_diagnostics.remoteFetches;
        publishDiagnostics();
        m_fetcher->fetch(
            RemoteRangeRequest{
                fetchId,
                source.originUrl,
                group->range,
                source.fileSize,
                source.strongEtag,
                source.lastModified,
                source.requestContext});
    }
}

void MediaCacheWorker::cancelOrphanedGroups()
{
    QVector<quint64> orphaned;
    for (auto group = m_groups.cbegin();
         group != m_groups.cend();
         ++group)
    {
        if (!groupHasWaiters(*group))
        {
            orphaned.append(group.key());
        }
    }
    for (const quint64 fetchId : orphaned)
    {
        const auto group = m_groups.constFind(fetchId);
        if (group == m_groups.cend())
        {
            continue;
        }
        if (group->active)
        {
            m_fetcher->cancel(fetchId);
        }
        else
        {
            removeGroup(fetchId);
        }
    }
}

bool MediaCacheWorker::groupHasWaiters(
    const FetchGroup& group) const
{
    for (const qint64 chunkIndex : group.chunkIndices)
    {
        if (group.deliveredChunks.contains(chunkIndex)) continue;
        if (!m_waiters.value(
                 ChunkKey{
                     group.cacheKey,
                     chunkIndex})
                 .isEmpty())
        {
            return true;
        }
    }
    return false;
}

void MediaCacheWorker::removeGroup(quint64 fetchId)
{
    const auto group = m_groups.find(fetchId);
    if (group == m_groups.end())
    {
        return;
    }
    for (const qint64 chunkIndex : group->chunkIndices)
    {
        const ChunkKey key{group->cacheKey, chunkIndex};
        if (m_chunkGroups.value(key) == fetchId) m_chunkGroups.remove(key);
    }
    m_pendingGroups.removeAll(fetchId);
    m_activeGroups.remove(fetchId);
    m_groups.erase(group);
}

void MediaCacheWorker::persistIndex(
    const CacheManifest& manifest)
{
    if (!m_index || !m_disk)
    {
        return;
    }
    const CacheEntrySummary summary =
        manifest.summary(
            m_disk->manifestRelativePath(
                manifest.cacheKey()));
    QString indexError;
    if (!m_index->upsert(summary, &indexError))
    {
        emit cacheDiagnostic(
            QStringLiteral("index-upsert"),
            manifest.cacheKey(),
            -1,
            indexError);
        return;
    }
    if (m_janitor)
    {
        m_janitor->scheduleQuotaCheck();
    }
}

void MediaCacheWorker::updateJanitorProtection()
{
    if (!m_janitor)
    {
        return;
    }
    QSet<QString> protectedKeys;
    const QList<QString> onlineKeys = m_sources.keys();
    protectedKeys.reserve(
        onlineKeys.size() + m_offlineCacheKeys.size());
    for (const QString& cacheKey : onlineKeys)
    {
        protectedKeys.insert(cacheKey);
    }
    protectedKeys.unite(m_offlineCacheKeys);
    m_janitor->setProtectedCacheKeys(protectedKeys);
}

void MediaCacheWorker::publishDiagnostics()
{
    emit diagnosticsChanged(m_diagnostics);
}

MediaCacheError MediaCacheWorker::mapRemoteError(
    const RemoteRangeError& remoteError) const
{
    switch (remoteError.code)
    {
    case RemoteRangeErrorCode::Cancelled:
        return error(
            MediaCacheErrorCode::Cancelled,
            remoteError.message,
            remoteError.recoverable);
    case RemoteRangeErrorCode::NetworkUnavailable:
        return error(
            MediaCacheErrorCode::NetworkUnavailable,
            remoteError.message,
            remoteError.recoverable);
    case RemoteRangeErrorCode::AuthenticationRequired:
        return error(
            MediaCacheErrorCode::AuthenticationRequired,
            remoteError.message,
            remoteError.recoverable);
    case RemoteRangeErrorCode::ServerFailure:
        return error(
            MediaCacheErrorCode::ServerFailure,
            remoteError.message,
            remoteError.recoverable);
    case RemoteRangeErrorCode::RangeRejected:
        return error(
            MediaCacheErrorCode::RangeRejected,
            remoteError.message,
            remoteError.recoverable);
    case RemoteRangeErrorCode::OriginVersionChanged:
        return error(
            MediaCacheErrorCode::OriginVersionChanged,
            remoteError.message,
            remoteError.recoverable);
    case RemoteRangeErrorCode::InvalidResponse:
        return error(
            MediaCacheErrorCode::InvalidResponse,
            remoteError.message,
            remoteError.recoverable);
    case RemoteRangeErrorCode::NetworkFailure:
    default:
        return error(
            MediaCacheErrorCode::NetworkFailure,
            remoteError.message,
            remoteError.recoverable);
    }
}

MediaCacheError MediaCacheWorker::error(
    MediaCacheErrorCode code,
    const QString& message,
    bool recoverable) const
{
    return MediaCacheError{code, message, recoverable};
}
