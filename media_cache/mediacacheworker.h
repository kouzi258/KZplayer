#ifndef MEDIACACHEWORKER_H
#define MEDIACACHEWORKER_H

#include "media_cache/mediacacheconfig.h"
#include "media_cache/mediacachetypes.h"
#include "media_cache/remoterangefetcher.h"

#include <QHash>
#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QString>
#include <QVector>
#include <QtGlobal>

#include <memory>

class CacheIndex;
class CacheJanitor;
class CacheManifest;
class DiskChunkStore;
class LoopbackStreamServer;
class MemoryChunkCache;
class QTemporaryFile;

class MediaCacheWorker final : public QObject
{
    Q_OBJECT

public:
    explicit MediaCacheWorker(QObject* parent = nullptr);
    ~MediaCacheWorker() override;

public slots:
    void initialize(const MediaCacheConfig& config);
    void shutdown();

    void ensureMedia(quint64 requestId,
                     const CacheMediaSource& source);
    void requestChunks(
        quint64 requestId,
        const QString& cacheKey,
        const QVector<qint64>& chunkIndices,
        CacheRequestPriority priority);
    void prefetchFirstChunks(
        quint64 requestId,
        const QString& cacheKey,
        qsizetype maximumChunkCount);
    void exportCompleteMedia(quint64 requestId,
                             const QString& cacheKey,
                             const QString& destinationPath);
    void cancelRequest(quint64 requestId);
    void forgetMedia(const QString& cacheKey);
    void createPlaybackLease(
        quint64 requestId,
        quint64 sessionId,
        const QString& cacheKey,
        qint64 expiresUtcMs);
    void createOfflinePlaybackLease(
        quint64 requestId,
        quint64 sessionId,
        const QString& mediaId,
        const QString& qualityProfile,
        qint64 expiresUtcMs);
    void revokeSession(quint64 sessionId);

signals:
    void initialized(bool available,
                     const QString& error);
    void mediaReady(quint64 requestId,
                    const QString& cacheKey);
    void playbackLeaseReady(
        quint64 requestId,
        quint64 sessionId,
        const QUrl& loopbackUrl);
    void offlinePlaybackLeaseReady(
        quint64 requestId,
        quint64 sessionId,
        const CacheEntrySummary& summary,
        const QUrl& loopbackUrl);
    void chunkReady(quint64 requestId,
                    const ChunkKey& key,
                    const QByteArray& bytes,
                    CacheChunkLevel level);
    void requestCompleted(quint64 requestId);
    void requestFailed(quint64 requestId,
                       const MediaCacheError& error);
    void exportProgress(quint64 requestId, int currentChunk, int totalChunks);
    void exportReady(quint64 requestId, const QString& destinationPath);
    void cacheDiagnostic(const QString& stage,
                         const QString& cacheKey,
                         qint64 chunkIndex,
                         const QString& detail);
    void diagnosticsChanged(
        const MediaCacheDiagnostics& diagnostics);
    void playbackThroughputMeasured(const QString& cacheKey, int kilobitsPerSecond);

private slots:
    void onFetchProgress(quint64 fetchId,
                         const ByteSpan& range,
                         const QByteArray& bytes);
    void onFetchSucceeded(quint64 fetchId,
                          const ByteSpan& range,
                          const QByteArray& bytes);
    void onFetchFailed(quint64 fetchId,
                       const RemoteRangeError& error);

private:
    struct RequestState
    {
        QSet<ChunkKey> pendingChunks;
        CacheRequestPriority priority =
            CacheRequestPriority::Playback;
    };

    struct FetchGroup
    {
        quint64 fetchId = 0;
        QString cacheKey;
        ByteSpan range;
        QVector<qint64> chunkIndices;
        CacheRequestPriority priority =
            CacheRequestPriority::Playback;
        bool active = false;
        qint64 receivedBytes = 0;
        qint64 fileSize = 0;
        qint64 chunkSize = 0;
        QSet<qint64> deliveredChunks;
        QElapsedTimer transferClock;
        qint64 lastSampleMs = 0;
        qint64 lastSampleBytes = -1;
    };

    void resetStorage();
    void acceptFetchBytes(quint64 fetchId, const ByteSpan& range,
                          const QByteArray& bytes, bool complete);
    void fulfillChunk(const ChunkKey& key,
                      const QByteArray& bytes,
                      CacheChunkLevel level);
    void failRequest(quint64 requestId,
                     const MediaCacheError& error);
    void enqueueFetchGroups(
        const QString& cacheKey,
        const QVector<qint64>& missingChunks,
        CacheRequestPriority priority);
    void elevateFetchGroup(
        quint64 fetchId,
        CacheRequestPriority priority);
    void pumpFetchQueue();
    void cancelOrphanedGroups();
    bool groupHasWaiters(const FetchGroup& group) const;
    void removeGroup(quint64 fetchId);
    void persistIndex(const CacheManifest& manifest);
    void updateJanitorProtection();
    void publishDiagnostics();
    void finalizeExport(quint64 requestId);
    void continueExport(quint64 requestId);
    void failExportAssembly(quint64 requestId, const MediaCacheError& error);
    MediaCacheError mapRemoteError(
        const RemoteRangeError& error) const;
    MediaCacheError error(
        MediaCacheErrorCode code,
        const QString& message,
        bool recoverable = true) const;

    bool m_initialized = false;
    MediaCacheConfig m_config;
    quint64 m_nextFetchId = 1;
    std::unique_ptr<MemoryChunkCache> m_memory;
    std::unique_ptr<DiskChunkStore> m_disk;
    std::unique_ptr<CacheIndex> m_index;
    std::unique_ptr<CacheJanitor> m_janitor;
    std::unique_ptr<RemoteRangeFetcher> m_fetcher;
    std::unique_ptr<LoopbackStreamServer> m_loopback;
    QHash<QString, CacheMediaSource> m_sources;
    QSet<QString> m_offlineCacheKeys;
    struct ExportState
    {
        QString cacheKey;
        QString destinationPath;
        int completedChunks = 0;
        int totalChunks = 0;
    };
    QHash<quint64, ExportState> m_exports;
    struct ExportAssembly
    {
        QString cacheKey;
        QString destinationPath;
        std::shared_ptr<QTemporaryFile> output;
        qint64 nextChunk = 0;
        qint64 totalChunks = 0;
        qint64 expectedBytes = 0;
        qint64 writtenBytes = 0;
    };
    QHash<quint64, ExportAssembly> m_assemblies;
    QHash<quint64, RequestState> m_requests;
    QHash<ChunkKey, QSet<quint64>> m_waiters;
    QHash<ChunkKey, quint64> m_chunkGroups;
    QHash<quint64, FetchGroup> m_groups;
    QElapsedTimer m_backgroundClock;
    qint64 m_backgroundDelayMs = 0;
    bool m_wakePending = false;
    QVector<quint64> m_pendingGroups;
    QSet<quint64> m_activeGroups;
    MediaCacheDiagnostics m_diagnostics;
};

#endif // MEDIACACHEWORKER_H
