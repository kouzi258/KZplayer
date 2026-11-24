#ifndef LYRICSTIMELINE_H
#define LYRICSTIMELINE_H

#include <QString>
#include <QVector>

class LyricsTimeline
{
public:
    bool parseFile(const QString& filePath);
    static QString findLocalFile(const QString& mediaPath, const QString& lyricHint,
                                 const QString& title, const QString& artist);
    void clear();

    bool isEmpty() const;
    int currentLineIndex(qint64 positionMs) const;
    QString lineAt(int index) const;
    qint64 timeAt(int index) const;

private:
    struct Line
    {
        qint64 timeMs = 0;
        QString text;
    };

    QVector<Line> m_lines;
};

#endif // LYRICSTIMELINE_H
