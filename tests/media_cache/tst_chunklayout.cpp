#include "media_cache/chunklayout.h"

#include <QTest>

class ChunkLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void calculatesChunkBoundaries();
    void mapsCrossChunkRange();
    void mergesMissingChunksWithinLimit();
};

void ChunkLayoutTest::calculatesChunkBoundaries()
{
    const ChunkLayout layout(1200, 512);
    QVERIFY(layout.isValid());
    QCOMPARE(layout.chunkCount(), 3);
    QCOMPARE(layout.chunkSpan(0).start, 0);
    QCOMPARE(layout.chunkSpan(0).end, 511);
    QCOMPARE(layout.chunkSpan(2).start, 1024);
    QCOMPARE(layout.chunkSpan(2).end, 1199);
}

void ChunkLayoutTest::mapsCrossChunkRange()
{
    const ChunkLayout layout(1200, 512);
    const QVector<ChunkSlice> slices =
        layout.slicesFor(ByteSpan{400, 700});
    QCOMPARE(slices.size(), 2);
    QCOMPARE(slices.at(0).chunkIndex, 0);
    QCOMPARE(slices.at(0).offsetInChunk, 400);
    QCOMPARE(slices.at(0).length, 112);
    QCOMPARE(slices.at(0).outputOffset, 0);
    QCOMPARE(slices.at(1).chunkIndex, 1);
    QCOMPARE(slices.at(1).offsetInChunk, 0);
    QCOMPARE(slices.at(1).length, 189);
    QCOMPARE(slices.at(1).outputOffset, 112);
}

void ChunkLayoutTest::mergesMissingChunksWithinLimit()
{
    const ChunkLayout layout(4096, 512);
    const QVector<ByteSpan> spans =
        layout.mergedFetchSpans({4, 1, 0, 2}, 1024);
    QCOMPARE(spans.size(), 3);
    QCOMPARE(spans.at(0).start, 0);
    QCOMPARE(spans.at(0).end, 1023);
    QCOMPARE(spans.at(1).start, 1024);
    QCOMPARE(spans.at(1).end, 1535);
    QCOMPARE(spans.at(2).start, 2048);
    QCOMPARE(spans.at(2).end, 2559);
}

QTEST_APPLESS_MAIN(ChunkLayoutTest)

#include "tst_chunklayout.moc"
