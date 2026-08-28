#include "lyricstimeline.h"

#include <QFile>
#include <QRegularExpression>
#include <QTextStream>
#include <QtGlobal>

#include <algorithm>

bool LyricsTimeline::parseFile(const QString& filePath)
{
    clear();

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        return false;
    }

    QTextStream stream(&file);
    const QRegularExpression pattern(
        QStringLiteral(R"(\[(\d+):(\d+)(?:\.(\d+))?\](.*))"));
    while (!stream.atEnd())
    {
        const QRegularExpressionMatch match =
            pattern.match(stream.readLine());
        if (!match.hasMatch())
        {
            continue;
        }

        QString fraction = match.captured(3);
        if (fraction.size() > 3)
        {
            fraction.truncate(3);
        }
        while (fraction.size() < 3)
        {
            fraction.append(QLatin1Char('0'));
        }

        Line line;
        line.timeMs =
            match.captured(1).toLongLong() * 60000
            + match.captured(2).toLongLong() * 1000
            + fraction.toLongLong();
        line.text = match.captured(4).trimmed();
        m_lines.append(line);
    }

    std::sort(m_lines.begin(),
              m_lines.end(),
              [](const Line& left, const Line& right) {
        return left.timeMs < right.timeMs;
    });
    return !m_lines.isEmpty();
}

void LyricsTimeline::clear()
{
    m_lines.clear();
}

bool LyricsTimeline::isEmpty() const
{
    return m_lines.isEmpty();
}

int LyricsTimeline::currentLineIndex(qint64 positionMs) const
{
    if (m_lines.isEmpty())
    {
        return -1;
    }
    if (positionMs <= m_lines.constFirst().timeMs)
    {
        return 0;
    }

    int left = 0;
    int right = m_lines.size() - 1;
    while (left <= right)
    {
        const int middle = left + (right - left) / 2;
        if (m_lines.at(middle).timeMs <= positionMs)
        {
            left = middle + 1;
        }
        else
        {
            right = middle - 1;
        }
    }
    return qMax(0, right);
}

QString LyricsTimeline::lineAt(int index) const
{
    if (index < 0 || index >= m_lines.size())
    {
        return {};
    }
    return m_lines.at(index).text;
}
