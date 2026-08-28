#include "media_cache/cachejanitor.h"

#include "media_cache/cacheindex.h"
#include "media_cache/diskchunkstore.h"

#include <QDateTime>
#include <QTimer>

namespace
{
constexpr qint64 kDayMs = 24LL * 60 * 60 * 1000;
constexpr int kMaximumCandidateBatch = 1000000;
}

CacheJanitor::CacheJanitor(
    const MediaCacheConfig& config,
    DiskChunkStore* diskStore,
    CacheIndex* index,
    QObject* parent)
    : QObject(parent)
    , m_config(config.normalized())
    , m_diskStore(diskStore)
    , m_index(index)
    , m_startupTimer(new QTimer(this))
    , m_periodicTimer(new QTimer(this))
    , m_quotaTimer(new QTimer(this))
{
    Q_ASSERT(m_diskStore);
    Q_ASSERT(m_index);
    m_startupTimer->setSingleShot(true);
    m_startupTimer->setInterval(30 * 1000);
    m_periodicTimer->setInterval(
        m_config.cleanupIntervalMinutes
        * 60 * 1000);
    m_quotaTimer->setSingleShot(true);
    m_quotaTimer->setInterval(0);

    connect(m_startupTimer,
            &QTimer::timeout,
            this,
            &CacheJanitor::runNow);
    connect(m_periodicTimer,
            &QTimer::timeout,
            this,
            &CacheJanitor::runNow);
    connect(m_quotaTimer,
            &QTimer::timeout,
            this,
            &CacheJanitor::runNow);
}

void CacheJanitor::start()
{
    m_startupTimer->start();
    m_periodicTimer->start();
}

void CacheJanitor::stop()
{
    m_startupTimer->stop();
    m_periodicTimer->stop();
    m_quotaTimer->stop();
}

void CacheJanitor::setProtectedCacheKeys(
    const QSet<QString>& cacheKeys)
{
    m_protectedCacheKeys = cacheKeys;
}

void CacheJanitor::scheduleQuotaCheck()
{
    if (!m_quotaTimer->isActive())
    {
        m_quotaTimer->start();
    }
}

void CacheJanitor::runNow()
{
    if (m_running)
    {
        return;
    }
    m_running = true;
    recoverInterruptedEvictions();

    QString indexError;
    QVector<CacheEntrySummary> candidates =
        m_index->evictionCandidates(
            kMaximumCandidateBatch,
            &indexError);
    if (!indexError.isEmpty())
    {
        emit diagnostic(
            QStringLiteral("candidate-query"),
            {},
            indexError);
        m_running = false;
        return;
    }

    const qint64 now =
        QDateTime::currentMSecsSinceEpoch();
    QSet<QString> removed;
    for (const CacheEntrySummary& candidate : candidates)
    {
        if (m_protectedCacheKeys.contains(
                candidate.cacheKey)
            || !isExpired(candidate, now))
        {
            continue;
        }
        if (evict(candidate))
        {
            removed.insert(candidate.cacheKey);
        }
    }

    qint64 total = 0;
    if (!m_index->totalStoredBytes(
            &total,
            &indexError))
    {
        emit diagnostic(
            QStringLiteral("quota-query"),
            {},
            indexError);
        m_running = false;
        return;
    }
    if (total > m_config.diskLimitBytes)
    {
        const qint64 target =
            (m_config.diskLimitBytes * 9) / 10;
        for (const CacheEntrySummary& candidate : candidates)
        {
            if (total <= target)
            {
                break;
            }
            if (removed.contains(candidate.cacheKey)
                || m_protectedCacheKeys.contains(
                    candidate.cacheKey))
            {
                continue;
            }
            if (evict(candidate))
            {
                removed.insert(candidate.cacheKey);
                total = qMax<qint64>(
                    0,
                    total - candidate.storedBytes);
            }
        }
    }
    m_running = false;
}

bool CacheJanitor::evict(
    const CacheEntrySummary& summary)
{
    QString error;
    if (!m_index->markEvicting(
            summary.cacheKey,
            &error))
    {
        emit diagnostic(
            QStringLiteral("mark-evicting"),
            summary.cacheKey,
            error);
        return false;
    }
    if (!m_diskStore->removeEntry(
            summary.cacheKey,
            &error))
    {
        emit diagnostic(
            QStringLiteral("disk-eviction"),
            summary.cacheKey,
            error);
        return false;
    }
    if (!m_index->remove(summary.cacheKey, &error))
    {
        emit diagnostic(
            QStringLiteral("index-eviction"),
            summary.cacheKey,
            error);
        return false;
    }
    emit entryEvicted(
        summary.cacheKey,
        qMax<qint64>(0, summary.storedBytes));
    return true;
}

void CacheJanitor::recoverInterruptedEvictions()
{
    QString error;
    const QVector<CacheEntrySummary> interrupted =
        m_index->interruptedEvictions(&error);
    if (!error.isEmpty())
    {
        emit diagnostic(
            QStringLiteral("eviction-recovery"),
            {},
            error);
        return;
    }
    for (const CacheEntrySummary& summary : interrupted)
    {
        if (m_protectedCacheKeys.contains(
                summary.cacheKey))
        {
            m_index->clearEvicting(
                summary.cacheKey,
                nullptr);
            continue;
        }
        evict(summary);
    }
}

bool CacheJanitor::isExpired(
    const CacheEntrySummary& summary,
    qint64 nowUtcMs) const
{
    const qint64 ttlDays =
        summary.complete
            ? m_config.completeTtlDays
            : m_config.partialTtlDays;
    const qint64 cutoff =
        nowUtcMs - ttlDays * kDayMs;
    return summary.lastAccessUtcMs < cutoff;
}
