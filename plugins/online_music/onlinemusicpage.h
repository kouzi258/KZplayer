#ifndef ONLINEMUSICPAGE_H
#define ONLINEMUSICPAGE_H

#include "interface/HostMediaTrack.h"

#include <QSet>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

class OnlineMusicPage final : public QWidget
{
    Q_OBJECT

public:
    explicit OnlineMusicPage(
        QWidget* parent = nullptr);

    void setTracks(
        const QList<HostMediaTrack>& tracks);
    void setFavoriteIds(
        const QSet<QString>& favoriteIds);
    void setLoading(
        const QString& message);
    void setError(
        const QString& message);
    void setPageTitle(
        const QString& title);
    QString searchText() const;

signals:
    void refreshRequested();
    void searchRequested(const QString& keyword);
    void playRequested(
        const QList<HostMediaTrack>& tracks,
        int index);
    void downloadRequested(
        const HostMediaTrack& track);
    void favoriteRequested(
        const HostMediaTrack& track,
        bool liked);
    void addToPlaylistRequested(
        const HostMediaTrack& track);

private:
    void rebuildRows();
    void playRow(int row);

    QLabel* m_title;
    QLabel* m_status;
    QLineEdit* m_search;
    QPushButton* m_searchButton;
    QPushButton* m_refreshButton;
    QPushButton* m_playAllButton;
    QTableWidget* m_table;
    QList<HostMediaTrack> m_tracks;
    QSet<QString> m_favoriteIds;
};

#endif // ONLINEMUSICPAGE_H
