#pragma once

#include <QVector>
#include <algorithm>

// Text ranges are UTF-16 offsets into the visible primary line. Times are
// absolute media times after applying the LRC offset, never wall-clock times.
struct LyricWord
{
    int offset = 0;
    int length = 0;
    qint64 startMs = 0;
    qint64 endMs = -1; // Open final syllable with no trailing marker.

    bool operator==(const LyricWord& other) const
    {
        return offset == other.offset && length == other.length && startMs == other.startMs &&
               endMs == other.endMs;
    }
};

struct LyricCursor
{
    int from = 0;
    int to = 0;
    qreal fraction = 0.;
};

inline LyricCursor lyricCursorAt(const QVector<LyricWord>& words, qint64 positionMs, qint64 lineEndMs = -1)
{
    const auto next = std::upper_bound(words.cbegin(), words.cend(), positionMs,
                                       [](qint64 ms, const LyricWord& word) { return ms < word.startMs; });
    if (next == words.cbegin())
        return {};
    const auto& word = *(next - 1);
    const qint64 end = word.endMs >= 0 ? word.endMs : lineEndMs;
    const qreal amount =
        end > word.startMs ? qBound(0., qreal(positionMs - word.startMs) / (end - word.startMs), 1.) : 1.;
    return {word.offset, word.offset + word.length, amount};
}
