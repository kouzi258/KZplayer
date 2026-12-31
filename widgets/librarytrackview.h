#pragma once

#include "commonpage.h"
#include <QListView>
#include <QPersistentModelIndex>

class LibraryTrackModel;

// Only the rows intersecting the viewport have interactive editors.
class LibraryTrackView final : public QListView
{
public:
    explicit LibraryTrackView(CommonPage* page);
    void setTracks(QVector<Music> tracks, PageType type, const QSet<QString>& mvAssets);
    void updateFavorite(const QString& id, bool liked);
    void setFavoritePending(const QString& id, bool pending);
    int count() const;
    QString musicIdAt(int row) const;
    MusicList visibleTracks() const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    LibraryTrackModel* m_tracks;
    QList<QPersistentModelIndex> m_open;
};
