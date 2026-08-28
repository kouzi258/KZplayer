#include "media_cache/chunklayout.h"

#include <QtGlobal>

#include <algorithm>
#include <limits>

ChunkLayout::ChunkLayout(qint64 fileSize,
                         qint64 chunkSize)
    : m_fileSize(fileSize)
    , m_chunkSize(chunkSize)
{
    if (fileSize > 0 && chunkSize > 0)
    {
        m_chunkCount = 1 + (fileSize - 1) / chunkSize;
    }
}

bool ChunkLayout::isValid() const
{
    return m_fileSize > 0
           && m_chunkSize > 0
           && m_chunkCount > 0;
}

qint64 ChunkLayout::fileSize() const
{
    return m_fileSize;
}

qint64 ChunkLayout::chunkSize() const
{
    return m_chunkSize;
}

qint64 ChunkLayout::chunkCount() const
{
    return m_chunkCount;
}

ByteSpan ChunkLayout::chunkSpan(
    qint64 chunkIndex) const
{
    if (!isValid()
        || chunkIndex < 0
        || chunkIndex >= m_chunkCount)
    {
        return {};
    }

    const qint64 start = chunkIndex * m_chunkSize;
    const qint64 remaining = m_fileSize - start;
    const qint64 length = qMin(m_chunkSize, remaining);
    return ByteSpan{start, start + length - 1};
}

QVector<ChunkSlice> ChunkLayout::slicesFor(
    const ByteSpan& requestedRange) const
{
    if (!isValid()
        || !requestedRange.isValid()
        || requestedRange.end >= m_fileSize)
    {
        return {};
    }

    const qint64 firstIndex =
        requestedRange.start / m_chunkSize;
    const qint64 lastIndex =
        requestedRange.end / m_chunkSize;
    const qint64 sliceCount =
        lastIndex - firstIndex + 1;
    if (sliceCount
        > std::numeric_limits<qsizetype>::max())
    {
        return {};
    }
    QVector<ChunkSlice> slices;
    slices.reserve(
        static_cast<qsizetype>(sliceCount));

    for (qint64 index = firstIndex;
         index <= lastIndex;
         ++index)
    {
        const ByteSpan span = chunkSpan(index);
        const qint64 selectedStart =
            qMax(span.start, requestedRange.start);
        const qint64 selectedEnd =
            qMin(span.end, requestedRange.end);
        slices.append(
            ChunkSlice{
                index,
                selectedStart - span.start,
                selectedEnd - selectedStart + 1,
                selectedStart - requestedRange.start});
    }
    return slices;
}

QVector<ByteSpan> ChunkLayout::mergedFetchSpans(
    const QVector<qint64>& missingChunkIndices,
    qint64 maxMergedBytes) const
{
    if (!isValid()
        || missingChunkIndices.isEmpty()
        || maxMergedBytes < m_chunkSize)
    {
        return {};
    }

    QVector<qint64> indices = missingChunkIndices;
    std::sort(indices.begin(), indices.end());
    indices.erase(
        std::unique(indices.begin(), indices.end()),
        indices.end());
    for (const qint64 index : indices)
    {
        if (index < 0 || index >= m_chunkCount)
        {
            return {};
        }
    }

    QVector<ByteSpan> spans;
    qint64 groupFirst = indices.constFirst();
    qint64 groupLast = groupFirst;
    for (qsizetype position = 1;
         position < indices.size();
         ++position)
    {
        const qint64 candidate = indices.at(position);
        const ByteSpan groupStartSpan =
            chunkSpan(groupFirst);
        const ByteSpan candidateSpan =
            chunkSpan(candidate);
        const qint64 candidateLength =
            candidateSpan.end - groupStartSpan.start + 1;
        if (candidate == groupLast + 1
            && candidateLength <= maxMergedBytes)
        {
            groupLast = candidate;
            continue;
        }

        spans.append(
            ByteSpan{chunkSpan(groupFirst).start,
                     chunkSpan(groupLast).end});
        groupFirst = candidate;
        groupLast = candidate;
    }

    spans.append(
        ByteSpan{chunkSpan(groupFirst).start,
                 chunkSpan(groupLast).end});
    return spans;
}
