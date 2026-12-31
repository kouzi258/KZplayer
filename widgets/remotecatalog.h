#pragma once

#include "interface/HostMediaTrack.h"
#include <QAbstractTableModel>
#include <QSet>
#include <QVariantAnimation>
#include <functional>

class QTableView;

// The two plugins present different operations over the same track data.
// Keep actions on model indexes rather than allocating a button per cell.
class RemoteCatalog final : public QAbstractTableModel
{
public:
    enum class Source { Hall, Server };
    enum class Action { None, Play, Favorite, Add, Download, Video };
    explicit RemoteCatalog(QTableView* view, Source source);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    bool setSongs(const QList<HostMediaTrack>& songs, bool newView = false);
    void setFavorites(const QSet<QString>& ids);
    void setPending(const QSet<QString>& ids, bool failed);
    void setSources(const QSet<QString>& local, const QSet<QString>& downloads,
                    const QHash<QString,QString>& sync);
    void setOffline(const QSet<QString>& ids);
    void setVideos(const QSet<QString>& ids);
    const QList<HostMediaTrack>& songs() const { return m_tracks; }
    bool liked(int row) const;
    std::function<void(Action,int)> onAction;

private:
    class Painter;
    friend class Painter;
    bool eventFilter(QObject* watched, QEvent* event) override;
    Action actionAt(const QModelIndex& index) const;
    void activate(const QModelIndex& index, bool play);
    void updateColumns();
    void highlight(const QModelIndex& index);
    void updateRow(int row) const;
    template<class Predicate>
    void notifyRows(int firstColumn, int lastColumn, Predicate differs);
    void changed(const QSet<QString>& before, const QSet<QString>& after);
    int videoColumn() const { return m_source == Source::Hall ? 9 : 7; }

    QTableView* m_view;
    Source m_source;
    QList<HostMediaTrack> m_tracks;
    QSet<QString> m_likes, m_pending, m_local, m_downloads, m_offline, m_videos;
    QHash<QString,QString> m_sync;
    bool m_failed = false;
    bool m_hasVideos = false;
    int m_hoverRow = -1;
    int m_hoverColumn = -1;
    QVariantAnimation m_pulse{this};
};
