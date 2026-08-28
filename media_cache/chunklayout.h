#ifndef CHUNKLAYOUT_H
#define CHUNKLAYOUT_H

#include "media_cache/mediacachetypes.h"

#include <QVector>
#include <QtGlobal>

class ChunkLayout
{
public:
    ChunkLayout(qint64 fileSize, qint64 chunkSize);

    bool isValid() const;
    qint64 fileSize() const;
    qint64 chunkSize() const;
    qint64 chunkCount() const;

    ByteSpan chunkSpan(qint64 chunkIndex) const;
    QVector<ChunkSlice> slicesFor(
        const ByteSpan& requestedRange) const;
    QVector<ByteSpan> mergedFetchSpans(
        const QVector<qint64>& missingChunkIndices,
        qint64 maxMergedBytes) const;

private:
    qint64 m_fileSize = 0;
    qint64 m_chunkSize = 0;
    qint64 m_chunkCount = 0;
};

#endif // CHUNKLAYOUT_H
