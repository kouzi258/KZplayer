#ifndef ONLINEMUSICPAGE_H
#define ONLINEMUSICPAGE_H

#include "interface/HostMediaTrack.h"

#include <QSet>
#include <QHash>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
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
    void rebuildRows();
    void playRow(int row);
    void updateColumns();
protected:
    void resizeEvent(QResizeEvent* event) override;
private:

    QLabel* m_title;
    QLabel* m_status;
    QLineEdit* m_search;
    QPushButton* m_searchButton;
    QPushButton* m_refreshButton;
    QPushButton* m_playAllButton;
    QTableWidget* m_table;
    QVBoxLayout* m_rootLayout;
    AccountPanel* m_accountPanel = nullptr;
    QList<HostMediaTrack> m_tracks;
    QSet<QString> m_favoriteIds;
    QSet<QString> m_pendingFavoriteIds;
    QSet<QString> m_localSourceIds;
    QSet<QString> m_downloadedIds;
    QHash<QString, QString> m_syncStates;
    bool m_syncFailed = false;
    QSet<QString> m_mvAssets;
};

#endif // ONLINEMUSICPAGE_H
