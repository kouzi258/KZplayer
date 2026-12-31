#include "lyricstimeline.h"
#include "library_core/lyricsidecar.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringConverter>
#include <QUrl>
#include <QTextBoundaryFinder>
#include <utility>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
QString decodeLyrics(const QByteArray& bytes)
{
    if (bytes.startsWith("\xFF\xFE")) {
        QStringDecoder decoder(QStringConverter::Utf16LE);
        return decoder.decode(QByteArrayView(bytes).sliced(2));
    }
    if (bytes.startsWith("\xFE\xFF")) {
        QStringDecoder decoder(QStringConverter::Utf16BE);
        return decoder.decode(QByteArrayView(bytes).sliced(2));
    }
    const QString utf8 = QString::fromUtf8(bytes);
#ifdef Q_OS_WIN
    // Older Windows LRC files commonly use GBK instead of UTF-8.
    if (utf8.contains(QChar::ReplacementCharacter) && !bytes.isEmpty()) {
        const int size = MultiByteToWideChar(936, MB_ERR_INVALID_CHARS,
                                             bytes.constData(), int(bytes.size()), nullptr, 0);
        if (size > 0) {
            QString decoded(size, Qt::Uninitialized);
            if (MultiByteToWideChar(936, MB_ERR_INVALID_CHARS, bytes.constData(),
                                    int(bytes.size()), reinterpret_cast<wchar_t*>(decoded.data()), size) == size)
                return decoded;
        }
    }
#endif
    return utf8;
}
qint64 clockTime(const QString& stamp)
{
    // Surrounding angle or square brackets are already matched by the caller.
    static const QRegularExpression pattern(QStringLiteral(R"(^(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?$)"));
    const auto match = pattern.match(stamp);
    if (!match.hasMatch() || match.captured(2).toInt() >= 60)
        return -1;
    return match.captured(1).toLongLong() * 60000 + match.captured(2).toInt() * 1000 +
           match.captured(3).leftJustified(3, QLatin1Char('0')).toInt();
}

struct TimedText
{
    QString text;
    QVector<LyricWord> words;
};

// Enhanced LRC uses absolute start marks, optionally followed by an end mark.
// Plain YRC supplies an explicit start and duration for each syllable.
TimedText readWords(const QString& payload, qint64 anchor, bool yrc)
{
    static const QRegularExpression inlineStamp(
        QStringLiteral(R"(<\d{1,5}:[^<>\r\n]{1,12}>|\[\d{1,5}:[^\[\]\r\n]{1,12}\])"));
    static const QRegularExpression durationStamp(QStringLiteral(R"(\((\d{1,11}),(\d{1,10})(?:,-?\d+)?\))"));
    auto matches = (yrc ? durationStamp : inlineStamp).globalMatch(payload);
    if (!matches.hasNext())
        return {payload.trimmed(), {}};

    TimedText result;
    bool valid = true;
    int cursor = 0;
    qint64 start = anchor, stop = -1;
    auto append = [&](int until, qint64 end) {
        const auto part = QStringView(payload).sliced(cursor, until - cursor);
        const int offset = result.text.size();
        result.text.append(part);
        if (part.trimmed().isEmpty())
            return;
        if (start < anchor || (end >= 0 && end <= start) ||
            (!result.words.isEmpty() && result.words.last().endMs > start))
            valid = false;
        result.words.append({offset, int(part.size()), start, end});
    };
    while (matches.hasNext()) {
        const auto mark = matches.next();
        const qint64 next = yrc ? mark.captured(1).toLongLong()
                                : clockTime(mark.captured().sliced(1, mark.capturedLength() - 2));
        append(mark.capturedStart(), yrc ? stop : next);
        if (next < start || next < anchor)
            valid = false;
        start = next;
        stop = yrc ? start + mark.captured(2).toLongLong() : -1;
        cursor = mark.capturedEnd();
    }
    append(payload.size(), stop);

    int leading = 0;
    while (leading < result.text.size() && result.text.at(leading).isSpace())
        ++leading;
    result.text = result.text.trimmed();
    QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, result.text);
    for (auto& word : result.words) {
        const int end = qMin<int>(result.text.size(), word.offset + word.length - leading);
        word.offset = qMax(0, word.offset - leading);
        word.length = end - word.offset;
        graphemes.setPosition(word.offset);
        if (!graphemes.isAtBoundary() || word.length <= 0)
            valid = false;
        graphemes.setPosition(end);
        if (!graphemes.isAtBoundary())
            valid = false;
    }
    if (!valid)
        result.words.clear();
    return result;
}

bool isLyricSidecar(const QFileInfo& file)
{
    const QString suffix = file.suffix().toLower();
    return suffix == QLatin1String("lrc") || suffix == QLatin1String("yrc");
}

QString localHint(const QString& mediaPath, const QString& lyricHint)
{
    const auto folder = QFileInfo(mediaPath).absoluteDir();
    if (!lyricHint.trimmed().isEmpty()) {
        const QUrl url(lyricHint.trimmed());
        const QString path = QDir::isAbsolutePath(lyricHint.trimmed()) ? lyricHint.trimmed()
                             : url.isLocalFile()                       ? url.toLocalFile()
                             : url.scheme().isEmpty()                  ? lyricHint.trimmed()
                                                                       : QString();
        if (!path.isEmpty() && (!mediaPath.isEmpty() || QDir::isAbsolutePath(path))) {
            const QFileInfo hint(QDir::isAbsolutePath(path) ? path : folder.filePath(path));
            if (hint.isFile() && isLyricSidecar(hint))
                return hint.absoluteFilePath();
        }
    }
    return {};
}

QString normalizedName(QString value)
{
    value = value.normalized(QString::NormalizationForm_KC).toCaseFolded();
    static const QRegularExpression punctuation(QStringLiteral(R"([^\p{L}\p{N}]+)"));
    return value.remove(punctuation);
}
}

bool LyricsTimeline::loadForTrack(const QString& mediaPath, const QString& lyricHint, const QString& title,
                                  const QString& artist)
{
    const auto path = findLocalFile(mediaPath, lyricHint, title, artist);
    if (path.isEmpty()) {
        clear();
        return false;
    }
    const bool readable = parseFile(path);
    // Respect an explicitly selected local file, including ordinary LRC.
    const QFileInfo selected(path);
    if (!localHint(mediaPath, lyricHint).isEmpty() || selected.suffix().toLower() != QLatin1String("lrc") ||
        hasWordTiming())
        return readable;

    const QFileInfo paired(LyricSidecar::path(selected, QStringLiteral(".yrc")));
    if (!paired.isFile())
        return readable;
    LyricsTimeline alternative;
    if (!alternative.parseFile(paired.absoluteFilePath()) || !alternative.hasWordTiming())
        return readable;
    // Keep translations only when the primary lyric and anchor agree.
    for (auto& line : alternative.m_lines) {
        const int i = currentLineIndex(line.timeMs);
        if (i < 0 || m_lines[i].timeMs != line.timeMs)
            continue;
        const auto& original = m_lines[i].text;
        if (original.contains(QLatin1Char('\n')) && original.section(QLatin1Char('\n'), 0, 0) == line.text)
            line.text = original;
    }
    m_lines = std::move(alternative.m_lines);
    m_hasWordTiming = true;
    return true;
}

bool LyricsTimeline::parseFile(const QString& filePath)
{
    clear();
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) return false;
    QString contents = decodeLyrics(file.readAll());
    contents.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    contents.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    static const QRegularExpression timestamp(QStringLiteral(R"(\[(\d{1,3}:\d{1,2}(?:[.:]\d{1,3})?)\])"));
    static const QRegularExpression yrcLine(QStringLiteral(R"(^\[(\d{1,11}),(\d{1,10})\]\s*(?=\(\d+,))"));
    static const QRegularExpression offsetPattern(
        QStringLiteral(R"(^\s*\[offset\s*:\s*([+-]?\d+)\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption);
    QVector<Line> parsed;
    qint64 offsetMs = 0;
    // Repeated verse tags share one row of text. Bound the expansion of cue
    // arrays as a second precaution in addition to the file byte limit.
    qsizetype remainingWords = 500000;
    for (const QString& raw : contents.split(QLatin1Char('\n'))) {
        const QString row = raw.trimmed();
        const auto offset = offsetPattern.match(row);
        if (offset.hasMatch()) {
            bool ok = false;
            const qint64 value = offset.captured(1).toLongLong(&ok);
            if (ok && value >= -600000 && value <= 600000) offsetMs = value;
            continue;
        }

        QVector<qint64> times;
        int textStart = 0;
        const auto yrc = yrcLine.match(row);
        if (yrc.hasMatch()) {
            times.append(yrc.captured(1).toLongLong());
            textStart = yrc.capturedEnd();
        } else {
            auto matches = timestamp.globalMatch(row);
            while (matches.hasNext()) {
                const auto match = matches.next();
                // Only adjacent leading tags repeat a line. A time after
                // actual text belongs to that line, including the trailing tag.
                if (!times.isEmpty() && !QStringView(row)
                                             .sliced(textStart, match.capturedStart() - textStart)
                                             .trimmed()
                                             .isEmpty())
                    break;
                const qint64 ms = clockTime(match.captured(1));
                if (ms < 0)
                    continue;
                times.append(ms);
                textStart = match.capturedEnd();
            }
        }
        if (times.isEmpty()) continue;
        const auto text = readWords(row.mid(textStart), times.front(), yrc.hasMatch());
        for (qint64 time : times) {
            Line line{time, text.text, {}};
            if (text.words.size() <= remainingWords) {
                remainingWords -= text.words.size();
                line.words = text.words;
                if (time != times.front()) {
                    const qint64 shift = time - times.front();
                    for (auto& word : line.words) {
                        word.startMs += shift;
                        if (word.endMs >= 0)
                            word.endMs += shift;
                    }
                }
            }
            parsed.append(std::move(line));
        }
    }
    for (Line& line : parsed) {
        line.timeMs = qMax<qint64>(0, line.timeMs + offsetMs);
        if (!offsetMs)
            continue;
        for (auto& word : line.words) {
            word.startMs = qMax<qint64>(0, word.startMs + offsetMs);
            if (word.endMs >= 0)
                word.endMs = qMax<qint64>(0, word.endMs + offsetMs);
        }
    }
    std::stable_sort(parsed.begin(), parsed.end(), [](const Line& a, const Line& b) {
        return a.timeMs < b.timeMs;
    });
    for (auto& line : parsed) {
        if (m_lines.isEmpty() || m_lines.constLast().timeMs != line.timeMs) {
            m_lines.append(std::move(line));
            continue;
        }
        if (line.text.isEmpty())
            continue;
        auto& existing = m_lines.last();
        // Prefer a timed original over its untimed duplicate or translation.
        // Keep the old stable order if both rows are plain LRC.
        if (existing.words.isEmpty() && !line.words.isEmpty()) {
            auto translations = existing.text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            translations.removeAll(line.text);
            existing = std::move(line);
            for (const auto& value : translations)
                existing.text += QLatin1Char('\n') + value;
        } else if (!existing.text.split(QLatin1Char('\n')).contains(line.text)) {
            if (!existing.text.isEmpty())
                existing.text += QLatin1Char('\n');
            existing.text += line.text;
        }
    }
    for (int i = 0; i + 1 < m_lines.size(); ++i) {
        auto& words = m_lines[i].words;
        if (words.isEmpty())
            continue;
        const auto next = m_lines[i + 1].timeMs;
        if (words.last().startMs >= next)
            words.clear();
        else if (words.last().endMs < 0 || words.last().endMs > next)
            words.last().endMs = next;
    }
    m_hasWordTiming =
        std::any_of(m_lines.cbegin(), m_lines.cend(), [](const Line& line) { return !line.words.isEmpty(); });
    return !m_lines.isEmpty();
}

QString LyricsTimeline::findLocalFile(const QString& mediaPath, const QString& lyricHint,
                                      const QString& title, const QString& artist)
{
    const QFileInfo media(mediaPath);
    const QDir folder = media.absoluteDir();
    const auto hint = localHint(mediaPath, lyricHint);
    if (!hint.isEmpty())
        return hint;
    if (!media.isFile()) return {};
    const QFileInfo exact(LyricSidecar::path(media));
    if (exact.isFile()) return exact.absoluteFilePath();
    const QFileInfo yrc(LyricSidecar::path(media, QStringLiteral(".yrc")));
    if (yrc.isFile())
        return yrc.absoluteFilePath();
    const QString track = normalizedName(title), singer = normalizedName(artist);
    QString best;
    int bestScore = 0;
    bool ambiguous = false;
    for (const QFileInfo& candidate : folder.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
        if (!isLyricSidecar(candidate))
            continue;
        const QString stem = normalizedName(candidate.completeBaseName());
        int score = 0;
        if (stem == normalizedName(media.completeBaseName())) score = 100;
        else if (track.size() >= 3 && stem == track) score = 90;
        else if (track.size() >= 3 && singer.size() >= 3
                 && stem.contains(track) && stem.contains(singer)) score = 80;
        if (score > bestScore) { bestScore = score; best = candidate.absoluteFilePath(); ambiguous = false; }
        else if (score > 0 && score == bestScore) ambiguous = true;
    }
    return ambiguous ? QString() : best;
}

void LyricsTimeline::clear()
{
    m_lines.clear();
    m_hasWordTiming = false;
}
QVector<LyricWord> LyricsTimeline::wordsAt(int index) const
{
    return index >= 0 && index < m_lines.size() ? m_lines.at(index).words : QVector<LyricWord>();
}
bool LyricsTimeline::isEmpty() const { return m_lines.isEmpty(); }
int LyricsTimeline::currentLineIndex(qint64 positionMs) const
{
    if (m_lines.isEmpty() || positionMs < m_lines.constFirst().timeMs) return -1;
    int left = 0, right = m_lines.size();
    while (left < right) {
        const int middle = left + (right - left) / 2;
        if (m_lines.at(middle).timeMs <= positionMs) left = middle + 1;
        else right = middle;
    }
    return left - 1;
}
QString LyricsTimeline::lineAt(int index) const
{
    return index >= 0 && index < m_lines.size() ? m_lines.at(index).text : QString();
}
qint64 LyricsTimeline::timeAt(int index) const
{
    return index >= 0 && index < m_lines.size() ? m_lines.at(index).timeMs : -1;
}
