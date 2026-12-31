#ifndef MUSICLIST_H
#define MUSICLIST_H

#include "music.h"

#include <QHash>
#include <QSet>
#include <QVector>

// Song identity and source changes go through the list. Mutable iterators would
// let callers change an ID or URL without invalidating the corresponding index.
class MusicList
{
public:
    using const_iterator = QVector<Music>::const_iterator;

    const_iterator begin() const { return musicList.cbegin(); }
    const_iterator end() const { return musicList.cend(); }
    const_iterator findMusicByMusicId(const QString& musicId) const;
    qsizetype size() const { return musicList.size(); }
    const Music& at(qsizetype index) const { return musicList.at(index); }
    quint64 catalogRevision() const { return musicList.isEmpty() ? 0 : m_revision; }

    void clear();
    void append(const Music& music);
    void upsert(const Music& music);
    bool setLiked(const QString& musicId, bool liked);
    void touchHistory(const Music& music);
    bool containsLocalPath(const QString& filePath) const;

    void addMusicsByUrl(const QList<QUrl>& musicUrls);
    void scanFromFolder(const QString& folderPath);
    void readFromDB(bool historyOnly = false);
    void writeToDB();

private:
    void catalogChanged();

    QVector<Music> musicList;
    QHash<QString, qsizetype> m_byId;
    QSet<QString> musicPaths;
    quint64 m_revision = 0;
};

#endif // MUSICLIST_H
