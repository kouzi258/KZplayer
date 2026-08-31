#ifndef PLAYBACKQUEUE_H
#define PLAYBACKQUEUE_H

#include <QUrl>
#include <QVector>
#include <QMetaType>

struct PlaybackQueueItem
{
    QString musicId;
    QString libraryEntryId;
    QString title;
    QString artist;
    QString album;
    QUrl url;
    QString coverUrl;
    QString lyricUrl;
    QString downloadUrl;
    QString quality;
    QString requestedQualityProfile;
    QString requestContextId;
    qint64 durationMs = 0;
    bool history = false;
};

Q_DECLARE_METATYPE(PlaybackQueueItem)

class PlaybackQueue
{
public:
    void clear();
    void setItems(const QVector<PlaybackQueueItem>& items, int currentIndex);
    void setCurrentIndex(int index);
    int currentIndex() const;
    int size() const;
    bool isEmpty() const;
    bool hasCurrent() const;

    QVector<PlaybackQueueItem> items() const;
    const PlaybackQueueItem* currentItem() const;
    const PlaybackQueueItem* itemAt(int index) const;

private:
    QVector<PlaybackQueueItem> m_items;
    int m_currentIndex = -1;
};

#endif // PLAYBACKQUEUE_H
