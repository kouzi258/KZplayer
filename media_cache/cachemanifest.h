#ifndef CACHEMANIFEST_H
#define CACHEMANIFEST_H

#include "media_cache/mediacachetypes.h"

#include <QByteArray>
#include <QString>
#include <QVector>
#include <QtGlobal>

class CacheManifest
{
public:
    static constexpr int SchemaVersion = 1;

    CacheManifest() = default;

    static CacheManifest create(
        const QString& cacheKey,
        const MediaCacheIdentity& identity,
        qint64 fileSize,
        const QString& contentType,
        qint64 chunkSize,
        qint64 lastAccessUtcMs = -1);

    static bool fromJson(const QByteArray& json,
                         CacheManifest* manifest,
                         QString* error = nullptr);
    QByteArray toJson(QString* error = nullptr) const;

    bool isValid(QString* error = nullptr) const;

    QString cacheKey() const;
    MediaCacheIdentity identity() const;
    qint64 fileSize() const;
    QString contentType() const;
    qint64 chunkSize() const;
    qint64 chunkCount() const;
    qint64 storedBytes() const;
    qint64 lastAccessUtcMs() const;
    bool isComplete() const;

    bool hasChunk(qint64 chunkIndex) const;
    ChunkDescriptor chunk(qint64 chunkIndex) const;
    bool recordChunk(qint64 chunkIndex,
                     qint64 byteLength,
                     const QByteArray& sha256);
    bool clearChunk(qint64 chunkIndex);
    void setLastAccessUtcMs(qint64 utcMs);

    CacheEntrySummary summary(
        const QString& manifestRelativePath) const;

private:
    void refreshTotals();

    QString m_cacheKey;
    MediaCacheIdentity m_identity;
    qint64 m_fileSize = 0;
    QString m_contentType;
    qint64 m_chunkSize = 0;
    qint64 m_storedBytes = 0;
    qint64 m_lastAccessUtcMs = 0;
    bool m_complete = false;
    QVector<ChunkDescriptor> m_chunks;
};

#endif // CACHEMANIFEST_H
