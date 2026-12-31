#ifndef ONLINEMUSICPAGE_H
#define ONLINEMUSICPAGE_H

#include "interface/HostMediaTrack.h"

#include <QSet>
#include <QHash>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableView;
class RemoteCatalog;
class CatalogScene;
class QVBoxLayout;
class AccountPanel;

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
    void setMvAssets(const QSet<QString>& assets);
    void setLoading(
        const QString& message);
    void setError(
        const QString& message);
    void setPageTitle(
        const QString& title);
    QString searchText() const;
    void setSearchText(const QString& value);
    void setAccountPanel(AccountPanel* panel);
    void setPendingFavoriteIds(const QSet<QString>& mediaIds,
                               bool syncFailed);
    void setTrackIndicators(const QSet<QString>& localSourceIds,
                            const QSet<QString>& downloadedIds,
                            const QHash<QString, QString>& syncStates);

signals:
    void refreshRequested();
    void mvRequested(const QString& assetId);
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
    void keepFavoriteOnDeviceRequested(const HostMediaTrack& track);
    void hideFavoriteOnDeviceRequested(const HostMediaTrack& track);

private:
    void playRow(int row);
    void updateResultsView(const QString& message);

    CatalogScene* m_scene = nullptr;
    QLabel* m_title;
    QLabel* m_status;
    QWidget* m_emptyPanel = nullptr;
    QLabel* m_emptyMessage = nullptr;
    QLineEdit* m_search;
    QPushButton* m_searchButton;
    QPushButton* m_refreshButton;
    QPushButton* m_playAllButton;
    QTableView* m_table;
    RemoteCatalog* m_catalog;
    QVBoxLayout* m_rootLayout;
    AccountPanel* m_accountPanel = nullptr;
};

#endif // ONLINEMUSICPAGE_H
