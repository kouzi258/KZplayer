#include "lyricstimeline.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringConverter>
#include <QUrl>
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
QString normalizedName(QString value)
{
    value = value.normalized(QString::NormalizationForm_KC).toCaseFolded();
    static const QRegularExpression punctuation(QStringLiteral(R"([^\p{L}\p{N}]+)"));
    return value.remove(punctuation);
}
}

bool LyricsTimeline::parseFile(const QString& filePath)
{
    clear();
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) return false;
    const QString contents = decodeLyrics(file.readAll());
    static const QRegularExpression timestamp(
        QStringLiteral(R"(\[(\d{1,3}):(\d{1,2})(?:[\.:](\d{1,3}))?\])"));
    static const QRegularExpression offsetPattern(
        QStringLiteral(R"(^\s*\[offset\s*:\s*([+-]?\d+)\]\s*$)"),
        QRegularExpression::CaseInsensitiveOption);
    QVector<Line> parsed;
    qint64 offsetMs = 0;
    for (const QString& raw : contents.split(QLatin1Char('\n'))) {
        const QString row = raw.trimmed();
        const auto offset = offsetPattern.match(row);
        if (offset.hasMatch()) {
            bool ok = false;
            const qint64 value = offset.captured(1).toLongLong(&ok);
            if (ok && value >= -600000 && value <= 600000) offsetMs = value;
            continue;
        }
        auto matches = timestamp.globalMatch(row);
        QVector<qint64> times;
        int textStart = 0;
        while (matches.hasNext()) {
            const auto match = matches.next();
            bool ok = false;
            const qint64 minutes = match.captured(1).toLongLong(&ok);
            const int seconds = match.captured(2).toInt();
            if (!ok || seconds >= 60) continue;
            QString fraction = match.captured(3);
            while (fraction.size() < 3) fraction.append(QLatin1Char('0'));
            times.append(minutes * 60000 + seconds * 1000 + fraction.toInt());
            textStart = match.capturedEnd();
        }
        if (times.isEmpty()) continue;
        const QString text = row.mid(textStart).trimmed();
        for (const qint64 time : times) parsed.append({time, text});
    }
    for (Line& line : parsed) line.timeMs = qMax<qint64>(0, line.timeMs + offsetMs);
    std::stable_sort(parsed.begin(), parsed.end(), [](const Line& a, const Line& b) {
        return a.timeMs < b.timeMs;
    });
    for (const Line& line : parsed) {
        if (m_lines.isEmpty() || m_lines.constLast().timeMs != line.timeMs) {
            m_lines.append(line);
        } else if (!line.text.isEmpty() && !m_lines.constLast().text.split(QLatin1Char('\n')).contains(line.text)) {
            if (!m_lines.last().text.isEmpty()) m_lines.last().text += QLatin1Char('\n');
            m_lines.last().text += line.text;
        }
    }
    return !m_lines.isEmpty();
}

QString LyricsTimeline::findLocalFile(const QString& mediaPath, const QString& lyricHint,
                                      const QString& title, const QString& artist)
{
    const QFileInfo media(mediaPath);
    const QDir folder = media.absoluteDir();
    if (!lyricHint.trimmed().isEmpty()) {
        const QUrl url(lyricHint.trimmed());
        const QString path = QDir::isAbsolutePath(lyricHint.trimmed()) ? lyricHint.trimmed()
            : url.isLocalFile() ? url.toLocalFile()
            : url.scheme().isEmpty() ? lyricHint.trimmed() : QString();
        if (!path.isEmpty() && (!mediaPath.isEmpty() || QDir::isAbsolutePath(path))) {
            const QFileInfo hint(QDir::isAbsolutePath(path) ? path : folder.filePath(path));
            if (hint.isFile() && hint.suffix().compare(QLatin1String("lrc"), Qt::CaseInsensitive) == 0)
                return hint.absoluteFilePath();
        }
    }
    if (!media.isFile()) return {};
    const QFileInfo exact(folder.filePath(media.completeBaseName() + QStringLiteral(".lrc")));
    if (exact.isFile()) return exact.absoluteFilePath();
    const QString track = normalizedName(title), singer = normalizedName(artist);
    QString best;
    int bestScore = 0;
    bool ambiguous = false;
    for (const QFileInfo& candidate : folder.entryInfoList(QDir::Files | QDir::NoSymLinks)) {
        if (candidate.suffix().compare(QLatin1String("lrc"), Qt::CaseInsensitive) != 0) continue;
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

void LyricsTimeline::clear() { m_lines.clear(); }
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
