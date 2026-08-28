#ifndef MEDIACACHETYPES_H
#define MEDIACACHETYPES_H

#include "lan_connection/lanconnectiontypes.h"

#include <QByteArray>
#include <QMetaType>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QtGlobal>

#include <limits>

struct MediaCacheIdentity
{
    QString mediaId;
    QString versionTag;
    QString qualityProfile;

    bool isValid() const
    {
        return !mediaId.trimmed().isEmpty()
               && !versionTag.trimmed().isEmpty();
    }
};

struct ChunkKey
{
    QString cacheKey;
    qint64 chunkIndex = -1;

    bool isValid() const
    {
        return !cacheKey.isEmpty() && chunkIndex >= 0;
    }

    friend bool operator==(const ChunkKey& left,
                           const ChunkKey& right)
    {
        return left.cacheKey == right.cacheKey
               && left.chunkIndex == right.chunkIndex;
    }
};

inline size_t qHash(const ChunkKey& key,
                    size_t seed = 0) noexcept
{
    seed = ::qHash(key.cacheKey, seed);
    return ::qHash(key.chunkIndex, seed);
}

struct ByteSpan
{
    qint64 start = 0;
    qint64 end = -1;

    bool isValid() const
    {
        return start >= 0
               && end >= start
               && end - start
                      < std::numeric_limits<qint64>::max();
    }

    qint64 length() const
    {
        return isValid() ? end - start + 1 : 0;
    }
};

struct ChunkSlice
{
    qint64 chunkIndex = -1;
    qint64 offsetInChunk = 0;
    qint64 length = 0;
    qint64 outputOffset = 0;

    bool isValid() const
    {
        return chunkIndex >= 0
               && offsetInChunk >= 0
               && length > 0
               && outputOffset >= 0;
    }
};

struct ChunkDescriptor
{
    qint64 chunkIndex = -1;
    ByteSpan span;
    QByteArray sha256;
    bool complete = false;
};

struct CacheEntrySummary
{
    QString cacheKey;
    MediaCacheIdentity identity;
    qint64 fileSize = 0;
    qint64 chunkSize = 0;
    qint64 chunkCount = 0;
    qint64 storedBytes = 0;
    qint64 lastAccessUtcMs = 0;
    QString contentType;
    QString manifestRelativePath;
    bool complete = false;
};

struct CacheMediaSource
{
    MediaCacheIdentity identity;
    QUrl originUrl;
    qint64 fileSize = -1;
    QString contentType;
    QString strongEtag;
    QString lastModified;
    LanRequestContext requestContext;

    QString expectedVersionTag() const
    {
        const QString etag = strongEtag.trimmed();
        const bool validStrongEtag =
            etag.size() >= 2
            && etag.startsWith(QLatin1Char('"'))
            && etag.endsWith(QLatin1Char('"'))
            && !etag.startsWith(
                QStringLiteral("W/"),
                Qt::CaseInsensitive);
        if (validStrongEtag)
        {
            return QStringLiteral("etag:") + etag;
        }
        if (!lastModified.trimmed().isEmpty()
            && fileSize > 0)
        {
            return QStringLiteral("modified:%1:%2")
                .arg(lastModified.trimmed())
                .arg(fileSize);
        }
        return {};
    }

    bool isEligible() const
    {
        const QString scheme = originUrl.scheme().toLower();
        const QString etag = strongEtag.trimmed();
        const bool validStrongEtag =
            etag.size() >= 2
            && etag.startsWith(QLatin1Char('"'))
            && etag.endsWith(QLatin1Char('"'))
            && !etag.startsWith(
                QStringLiteral("W/"),
                Qt::CaseInsensitive);
        return identity.isValid()
               && originUrl.isValid()
               && (scheme == QStringLiteral("http")
                   || scheme == QStringLiteral("https"))
               && fileSize > 0
               && (validStrongEtag
                   || !lastModified.trimmed().isEmpty())
               && identity.versionTag
                      == expectedVersionTag();
    }
};

enum class CacheRequestPriority
{
    Prefetch = 0,
    Playback = 1,
    Seek = 2
};

enum class CacheChunkLevel
{
    Memory,
    Disk,
    Network
};

enum class MediaCacheErrorCode
{
    InvalidRequest,
    NotInitialized,
    CacheUnavailable,
    NetworkUnavailable,
    NetworkFailure,
    AuthenticationRequired,
    ServerFailure,
    RangeRejected,
    OriginVersionChanged,
    InvalidResponse,
    Cancelled
};

struct MediaCacheError
{
    MediaCacheErrorCode code =
        MediaCacheErrorCode::CacheUnavailable;
    QString message;
    bool recoverable = true;
};

struct MediaCacheDiagnostics
{
    quint64 memoryHits = 0;
    quint64 diskHits = 0;
    quint64 remoteFetches = 0;
    quint64 deduplicatedFetches = 0;
    quint64 bytesFromMemory = 0;
    quint64 bytesFromDisk = 0;
    quint64 bytesFromNetwork = 0;
    quint64 evictedBytes = 0;
    quint64 checksumFailures = 0;
    quint64 fallbackCount = 0;
};

Q_DECLARE_METATYPE(MediaCacheIdentity)
Q_DECLARE_METATYPE(ChunkKey)
Q_DECLARE_METATYPE(ByteSpan)
Q_DECLARE_METATYPE(ChunkSlice)
Q_DECLARE_METATYPE(ChunkDescriptor)
Q_DECLARE_METATYPE(CacheEntrySummary)
Q_DECLARE_METATYPE(CacheMediaSource)
Q_DECLARE_METATYPE(CacheRequestPriority)
Q_DECLARE_METATYPE(CacheChunkLevel)
Q_DECLARE_METATYPE(MediaCacheError)
Q_DECLARE_METATYPE(MediaCacheDiagnostics)

#endif // MEDIACACHETYPES_H
