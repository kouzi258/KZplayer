#include "media_cache/memorychunkcache.h"

#include <QTest>

class MemoryChunkCacheTest : public QObject
{
    Q_OBJECT

private slots:
    void evictsLeastRecentlyUsedChunk();
    void protectsPinnedChunks();
    void accountsForReplacementSize();
    void trimsAfterCapacityReduction();
    void removesWholeEntry();
};

namespace
{
ChunkKey key(const char* entry, qint64 chunk)
{
    return ChunkKey{
        QString::fromLatin1(entry),
        chunk};
}
}

void MemoryChunkCacheTest::evictsLeastRecentlyUsedChunk()
{
    MemoryChunkCache cache(6);
    const ChunkKey first = key("entry", 0);
    const ChunkKey second = key("entry", 1);
    const ChunkKey third = key("entry", 2);

    QVERIFY(cache.put(first, QByteArray("aaa")));
    QVERIFY(cache.put(second, QByteArray("bbb")));

    QByteArray bytes;
    QVERIFY(cache.get(first, &bytes));
    QCOMPARE(bytes, QByteArray("aaa"));
    QVERIFY(cache.put(third, QByteArray("ccc")));

    QVERIFY(cache.contains(first));
    QVERIFY(!cache.contains(second));
    QVERIFY(cache.contains(third));
    QCOMPARE(cache.usedBytes(), qint64(6));
    QCOMPARE(cache.stats().evictionCount, quint64(1));
}

void MemoryChunkCacheTest::protectsPinnedChunks()
{
    MemoryChunkCache cache(6);
    const ChunkKey first = key("entry", 0);
    const ChunkKey second = key("entry", 1);
    const ChunkKey third = key("entry", 2);
    const ChunkKey fourth = key("entry", 3);

    QVERIFY(cache.put(first, QByteArray("aaa")));
    QVERIFY(cache.put(second, QByteArray("bbb")));
    QVERIFY(cache.pin(first));
    QVERIFY(cache.put(third, QByteArray("ccc")));

    QVERIFY(cache.contains(first));
    QVERIFY(!cache.contains(second));
    QVERIFY(cache.pin(third));
    QVERIFY(!cache.put(fourth, QByteArray("ddd")));
    QCOMPARE(cache.usedBytes(), qint64(6));
}

void MemoryChunkCacheTest::accountsForReplacementSize()
{
    MemoryChunkCache cache(7);
    const ChunkKey first = key("entry", 0);
    const ChunkKey second = key("entry", 1);

    QVERIFY(cache.put(first, QByteArray("aaa")));
    QVERIFY(cache.put(second, QByteArray("bbb")));
    QVERIFY(cache.put(first, QByteArray("aaaa")));
    QCOMPARE(cache.usedBytes(), qint64(7));
    QVERIFY(cache.contains(second));

    QVERIFY(cache.put(first, QByteArray("aaaaa")));
    QCOMPARE(cache.usedBytes(), qint64(5));
    QVERIFY(!cache.contains(second));
}

void MemoryChunkCacheTest::trimsAfterCapacityReduction()
{
    MemoryChunkCache cache(6);
    const ChunkKey first = key("entry", 0);
    const ChunkKey second = key("entry", 1);

    QVERIFY(cache.put(first, QByteArray("aaa")));
    QVERIFY(cache.put(second, QByteArray("bbb")));
    QVERIFY(cache.pin(first));

    cache.setCapacityBytes(2);
    QVERIFY(cache.contains(first));
    QVERIFY(!cache.contains(second));
    QCOMPARE(cache.usedBytes(), qint64(3));

    QVERIFY(cache.unpin(first));
    QCOMPARE(cache.usedBytes(), qint64(0));
}

void MemoryChunkCacheTest::removesWholeEntry()
{
    MemoryChunkCache cache(32);
    QVERIFY(cache.put(key("first", 0), QByteArray("a")));
    QVERIFY(cache.put(key("second", 0), QByteArray("bb")));
    QVERIFY(cache.put(key("first", 1), QByteArray("ccc")));

    QCOMPARE(cache.removeEntry(QStringLiteral("first")),
             qsizetype(2));
    QCOMPARE(cache.chunkCount(), qsizetype(1));
    QCOMPARE(cache.usedBytes(), qint64(2));
}

QTEST_APPLESS_MAIN(MemoryChunkCacheTest)

#include "tst_memorychunkcache.moc"
