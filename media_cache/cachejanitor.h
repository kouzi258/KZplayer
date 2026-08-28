#ifndef CACHEJANITOR_H
#define CACHEJANITOR_H

#include "media_cache/mediacacheconfig.h"
#include "media_cache/mediacachetypes.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QtGlobal>

class CacheIndex;
class DiskChunkStore;
class QTimer;

class CacheJanitor final : public QObject
{
    Q_OBJECT

public:
    CacheJanitor(const MediaCacheConfig& config,
                 DiskChunkStore* diskStore,
                 CacheIndex* index,
                 QObject* parent = nullptr);

    void start();
    void stop();
    void setProtectedCacheKeys(
        const QSet<QString>& cacheKeys);
    void scheduleQuotaCheck();

public slots:
    void runNow();

signals:
    void entryEvicted(const QString& cacheKey,
                      qint64 storedBytes);
    void diagnostic(const QString& stage,
                    const QString& cacheKey,
                    const QString& detail);

private:
    bool evict(const CacheEntrySummary& summary);
    void recoverInterruptedEvictions();
    bool isExpired(const CacheEntrySummary& summary,
                   qint64 nowUtcMs) const;

    MediaCacheConfig m_config;
    DiskChunkStore* m_diskStore = nullptr;
    CacheIndex* m_index = nullptr;
    QTimer* m_startupTimer = nullptr;
    QTimer* m_periodicTimer = nullptr;
    QTimer* m_quotaTimer = nullptr;
    QSet<QString> m_protectedCacheKeys;
    bool m_running = false;
};

#endif // CACHEJANITOR_H
