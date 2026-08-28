#ifndef MEMORYCHUNKCACHE_H
#define MEMORYCHUNKCACHE_H

#include "media_cache/mediacachetypes.h"

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QtGlobal>

#include <list>

struct MemoryChunkCacheStats
{
    qint64 capacityBytes = 0;
    qint64 usedBytes = 0;
    qsizetype chunkCount = 0;
    quint64 hitCount = 0;
    quint64 missCount = 0;
    quint64 evictionCount = 0;
};

class MemoryChunkCache
{
public:
    explicit MemoryChunkCache(qint64 capacityBytes = 0);

    qint64 capacityBytes() const;
    qint64 usedBytes() const;
    qsizetype chunkCount() const;

    bool contains(const ChunkKey& key) const;
    bool get(const ChunkKey& key, QByteArray* bytes);
    bool put(const ChunkKey& key, QByteArray bytes);

    bool pin(const ChunkKey& key);
    bool unpin(const ChunkKey& key);
    bool isPinned(const ChunkKey& key) const;

    bool remove(const ChunkKey& key);
    qsizetype removeEntry(const QString& cacheKey);
    void clear();
    void setCapacityBytes(qint64 capacityBytes);

    MemoryChunkCacheStats stats() const;

private:
    using LruList = std::list<ChunkKey>;

    struct Entry
    {
        QByteArray bytes;
        int pinCount = 0;
        LruList::iterator lruPosition;
    };

    void touch(QHash<ChunkKey, Entry>::iterator entry);
    bool makeRoom(qint64 additionalBytes,
                  const ChunkKey* protectedKey);
    void trimToCapacity();
    bool evictOne(const ChunkKey* protectedKey);

    qint64 m_capacityBytes = 0;
    qint64 m_usedBytes = 0;
    QHash<ChunkKey, Entry> m_entries;
    LruList m_lru;
    quint64 m_hitCount = 0;
    quint64 m_missCount = 0;
    quint64 m_evictionCount = 0;
};

#endif // MEMORYCHUNKCACHE_H
