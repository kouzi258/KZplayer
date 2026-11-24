#ifndef MEDIACACHEGATEWAY_H
#define MEDIACACHEGATEWAY_H

#include "media_cache/mediacacheconfig.h"
#include "media_cache/mediacachetypes.h"
#include "playablemedia.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QtGlobal>

class MediaCacheWorker;
class QThread;

struct MediaCacheHealthSnapshot
{
    bool enabled = false;
    bool initialized = false;
    bool available = false;
    qsizetype pendingLeaseCount = 0;
    qsizetype activeLeaseCount = 0;
    QString lastError;
    MediaCacheDiagnostics diagnostics;
};

Q_DECLARE_METATYPE(MediaCacheHealthSnapshot)

class MediaCacheGateway final : public QObject
{
    Q_OBJECT

public:
    explicit MediaCacheGateway(QObject* parent = nullptr);
    ~MediaCacheGateway() override;

    void start(const MediaCacheConfig& config);
    void requestPlaybackLease(
        quint64 sessionId,
        const PlayableMedia& media);
    void requestOfflineLease(
        quint64 sessionId,
        const PlayableMedia& mediaTemplate);
    void prefetchMedia(quint64 generation,
                       const PlayableMedia& media);
    bool requestPinnedExport(quint64 operationId,
                             const PlayableMedia& media,
                             const QString& destinationPath);
    void cancelPinnedExport(quint64 operationId);
    void cancelPrefetch();
    void cancelBefore(quint64 sessionId);
    void releaseSession(quint64 sessionId);
    void shutdown();

    MediaCacheHealthSnapshot healthSnapshot() const;
    bool isCacheEligible(
        const PlayableMedia& media) const;

signals:
    void leaseReady(quint64 sessionId,
                    const PlayableMedia& media);
    void leaseBypassed(quint64 sessionId,
                       const PlayableMedia& media);
    void offlineLeaseUnavailable(
        quint64 sessionId,
        const MediaCacheError& error);
    void healthChanged(
        const MediaCacheHealthSnapshot& health);
    void exportProgress(quint64 operationId, int currentChunk, int totalChunks);
    void exportReady(quint64 operationId, const QString& destinationPath);
    void exportFailed(quint64 operationId, const MediaCacheError& error);
    void playbackThroughputMeasured(quint64 sessionId, int kilobitsPerSecond);

    void initializeWorker(
        const MediaCacheConfig& config);
    void ensureMediaOnWorker(
        quint64 requestId,
        const CacheMediaSource& source);
    void createLeaseOnWorker(
        quint64 requestId,
        quint64 sessionId,
        const QString& cacheKey,
        qint64 expiresUtcMs);
    void createOfflineLeaseOnWorker(
        quint64 requestId,
        quint64 sessionId,
        const QString& mediaId,
        const QString& qualityProfile,
        qint64 expiresUtcMs);
    void revokeSessionOnWorker(quint64 sessionId);
    void forgetMediaOnWorker(const QString& cacheKey);
    void prefetchChunksOnWorker(
        quint64 requestId,
        const QString& cacheKey,
        qsizetype maximumChunkCount);
    void exportMediaOnWorker(quint64 requestId,
                             const QString& cacheKey,
                             const QString& destinationPath);
    void cancelRequestOnWorker(quint64 requestId);

private slots:
    void onWorkerInitialized(bool available,
                             const QString& error);
    void onMediaReady(quint64 requestId,
                      const QString& cacheKey);
    void onPlaybackLeaseReady(
        quint64 requestId,
        quint64 sessionId,
        const QUrl& loopbackUrl);
    void onOfflinePlaybackLeaseReady(
        quint64 requestId,
        quint64 sessionId,
        const CacheEntrySummary& summary,
        const QUrl& loopbackUrl);
    void onWorkerRequestFailed(
        quint64 requestId,
        const MediaCacheError& error);
    void onWorkerRequestCompleted(quint64 requestId);
    void onWorkerExportProgress(quint64 requestId, int currentChunk, int totalChunks);
    void onWorkerExportReady(quint64 requestId, const QString& destinationPath);
    void onWorkerDiagnosticsChanged(
        const MediaCacheDiagnostics& diagnostics);

private:
    enum class State
    {
        Stopped,
        Starting,
        Ready,
        Unavailable
    };

    struct PendingLease
    {
        quint64 requestId = 0;
        quint64 sessionId = 0;
        PlayableMedia originalMedia;
        QString cacheKey;
        bool ensureDispatched = false;
        bool offline = false;
    };

    struct PendingPrefetch
    {
        quint64 requestId = 0;
        quint64 generation = 0;
        PlayableMedia media;
        QString cacheKey;
        bool ensureDispatched = false;
        bool chunksDispatched = false;
    };

    struct PendingExport
    {
        quint64 requestId = 0;
        quint64 operationId = 0;
        PlayableMedia media;
        QString destinationPath;
        QString cacheKey;
        bool ensureDispatched = false;
    };

    CacheMediaSource sourceFor(
        const PlayableMedia& media) const;
    void dispatchPending();
    void bypassPending(quint64 requestId);
    void failPendingExports(const MediaCacheError& error);
    void forgetIfUnreferenced(const QString& cacheKey);
    void publishHealth();
    quint64 nextRequestId();

    State m_state = State::Stopped;
    MediaCacheConfig m_config;
    QThread* m_thread = nullptr;
    MediaCacheWorker* m_worker = nullptr;
    quint64 m_nextRequestId = 1;
    QHash<quint64, PendingLease> m_pending;
    QHash<quint64, PendingPrefetch> m_prefetches;
    QHash<quint64, PendingExport> m_exports;
    QHash<quint64, quint64> m_exportOperations;
    QHash<quint64, quint64> m_sessionRequests;
    QHash<quint64, QString> m_activeSessions;
    QString m_lastError;
    MediaCacheDiagnostics m_diagnostics;
};

#endif // MEDIACACHEGATEWAY_H
