#include "media_cache/memorychunkcache.h"

#include <utility>

MemoryChunkCache::MemoryChunkCache(qint64 capacityBytes)
    : m_capacityBytes(qMax<qint64>(0, capacityBytes))
{
}

qint64 MemoryChunkCache::capacityBytes() const
{
    return m_capacityBytes;
}

qint64 MemoryChunkCache::usedBytes() const
{
    return m_usedBytes;
}

qsizetype MemoryChunkCache::chunkCount() const
{
    return m_entries.size();
}

bool MemoryChunkCache::contains(const ChunkKey& key) const
{
    return m_entries.contains(key);
}

bool MemoryChunkCache::get(const ChunkKey& key,
                           QByteArray* bytes)
{
    auto entry = m_entries.find(key);
    if (entry == m_entries.end())
    {
        ++m_missCount;
        return false;
    }

    ++m_hitCount;
    touch(entry);
    if (bytes)
    {
        *bytes = entry->bytes;
    }
    return true;
}

bool MemoryChunkCache::put(const ChunkKey& key,
                           QByteArray bytes)
{
    if (!key.isValid())
    {
        return false;
    }

    const qint64 newSize =
        static_cast<qint64>(bytes.size());
    if (newSize <= 0 || newSize > m_capacityBytes)
    {
        return false;
    }

    auto existing = m_entries.find(key);
    if (existing != m_entries.end())
    {
        const qint64 oldSize =
            static_cast<qint64>(existing->bytes.size());
        const qint64 growth = newSize - oldSize;
        if (growth > 0 && !makeRoom(growth, &key))
        {
            return false;
        }

        existing = m_entries.find(key);
        if (existing == m_entries.end())
        {
            return false;
        }
        existing->bytes = std::move(bytes);
        m_usedBytes += growth;
        touch(existing);
        return true;
    }

    if (!makeRoom(newSize, nullptr))
    {
        return false;
    }

    m_lru.push_front(key);
    Entry entry;
    entry.bytes = std::move(bytes);
    entry.lruPosition = m_lru.begin();
    m_usedBytes += newSize;
    m_entries.insert(key, std::move(entry));
    return true;
}

bool MemoryChunkCache::pin(const ChunkKey& key)
{
    auto entry = m_entries.find(key);
    if (entry == m_entries.end())
    {
        return false;
    }
    ++entry->pinCount;
    touch(entry);
    return true;
}

bool MemoryChunkCache::unpin(const ChunkKey& key)
{
    auto entry = m_entries.find(key);
    if (entry == m_entries.end() || entry->pinCount <= 0)
    {
        return false;
    }

    --entry->pinCount;
    trimToCapacity();
    return true;
}

bool MemoryChunkCache::isPinned(const ChunkKey& key) const
{
    const auto entry = m_entries.constFind(key);
    return entry != m_entries.cend()
           && entry->pinCount > 0;
}

bool MemoryChunkCache::remove(const ChunkKey& key)
{
    auto entry = m_entries.find(key);
    if (entry == m_entries.end())
    {
        return false;
    }

    m_usedBytes -=
        static_cast<qint64>(entry->bytes.size());
    m_lru.erase(entry->lruPosition);
    m_entries.erase(entry);
    return true;
}

qsizetype MemoryChunkCache::removeEntry(
    const QString& cacheKey)
{
    if (cacheKey.isEmpty())
    {
        return 0;
    }

    qsizetype removed = 0;
    for (auto entry = m_entries.begin();
         entry != m_entries.end();)
    {
        if (entry.key().cacheKey != cacheKey)
        {
            ++entry;
            continue;
        }

        m_usedBytes -=
            static_cast<qint64>(entry->bytes.size());
        m_lru.erase(entry->lruPosition);
        entry = m_entries.erase(entry);
        ++removed;
    }
    return removed;
}

void MemoryChunkCache::clear()
{
    m_entries.clear();
    m_lru.clear();
    m_usedBytes = 0;
}

void MemoryChunkCache::setCapacityBytes(
    qint64 capacityBytes)
{
    m_capacityBytes = qMax<qint64>(0, capacityBytes);
    trimToCapacity();
}

MemoryChunkCacheStats MemoryChunkCache::stats() const
{
    return MemoryChunkCacheStats{
        m_capacityBytes,
        m_usedBytes,
        m_entries.size(),
        m_hitCount,
        m_missCount,
        m_evictionCount};
}

void MemoryChunkCache::touch(
    QHash<ChunkKey, Entry>::iterator entry)
{
    if (entry->lruPosition == m_lru.begin())
    {
        return;
    }
    m_lru.splice(
        m_lru.begin(),
        m_lru,
        entry->lruPosition);
    entry->lruPosition = m_lru.begin();
}

bool MemoryChunkCache::makeRoom(
    qint64 additionalBytes,
    const ChunkKey* protectedKey)
{
    if (additionalBytes <= 0)
    {
        return true;
    }
    if (additionalBytes > m_capacityBytes)
    {
        return false;
    }
    if (m_usedBytes
        <= m_capacityBytes - additionalBytes)
    {
        return true;
    }

    qint64 evictableBytes = 0;
    for (auto position = m_lru.crbegin();
         position != m_lru.crend();
         ++position)
    {
        if (protectedKey && *position == *protectedKey)
        {
            continue;
        }
        const auto entry = m_entries.constFind(*position);
        if (entry != m_entries.cend()
            && entry->pinCount == 0)
        {
            evictableBytes +=
                static_cast<qint64>(
                    entry->bytes.size());
        }
    }

    const qint64 requiredBytes =
        m_usedBytes + additionalBytes
        - m_capacityBytes;
    if (evictableBytes < requiredBytes)
    {
        return false;
    }

    while (m_usedBytes
           > m_capacityBytes - additionalBytes)
    {
        if (!evictOne(protectedKey))
        {
            return false;
        }
    }
    return true;
}

void MemoryChunkCache::trimToCapacity()
{
    while (m_usedBytes > m_capacityBytes)
    {
        if (!evictOne(nullptr))
        {
            break;
        }
    }
}

bool MemoryChunkCache::evictOne(
    const ChunkKey* protectedKey)
{
    for (auto position = m_lru.crbegin();
         position != m_lru.crend();
         ++position)
    {
        if (protectedKey && *position == *protectedKey)
        {
            continue;
        }

        auto entry = m_entries.find(*position);
        if (entry == m_entries.end()
            || entry->pinCount > 0)
        {
            continue;
        }

        m_usedBytes -=
            static_cast<qint64>(entry->bytes.size());
        const auto lruPosition = entry->lruPosition;
        m_entries.erase(entry);
        m_lru.erase(lruPosition);
        ++m_evictionCount;
        return true;
    }
    return false;
}
