#ifndef LYRICSTIMELINE_H
#define LYRICSTIMELINE_H

#include <QString>
#include <QVector>
#include "lyricword.h"

class LyricsTimeline
{
public:
    bool loadForTrack(const QString& mediaPath, const QString& lyricHint, const QString& title,
                      const QString& artist);
    bool parseFile(const QString& filePath);
    static QString findLocalFile(const QString& mediaPath, const QString& lyricHint,
                                 const QString& title, const QString& artist);
    void clear();

    bool isEmpty() const;
    bool hasWordTiming() const { return m_hasWordTiming; }
    int currentLineIndex(qint64 positionMs) const;
    QString lineAt(int index) const;
    qint64 timeAt(int index) const;
    QVector<LyricWord> wordsAt(int index) const;

private:
    struct Line
    {
        qint64 timeMs = 0;
        QString text;
        QVector<LyricWord> words;
    };

    QVector<Line> m_lines;
    bool m_hasWordTiming = false;
};

#endif // LYRICSTIMELINE_H
