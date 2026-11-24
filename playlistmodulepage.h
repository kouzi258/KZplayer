#ifndef PLAYLISTMODULEPAGE_H
#define PLAYLISTMODULEPAGE_H

#include <QWidget>
#include <QList>
#include <QStringList>

#include "music.h"
#include "playlist_module/playliststore.h"

class IPlaylistLibrary;

class QGridLayout;
class QLabel;
class QListWidget;
class QDragEnterEvent;
class QDropEvent;
class QEvent;
class QObject;
class QPushButton;
class QResizeEvent;
class QScrollArea;
class QStackedWidget;
class QUrl;
class QVBoxLayout;

class PlaylistModulePage : public QWidget
{
    Q_OBJECT

public:
    explicit PlaylistModulePage(IPlaylistLibrary* library, QWidget* parent = nullptr);

    void addImportedMusicToPlaylist(const QStringList& importedPaths, int playlistId);
    void selectPlaylistForMusic(const Music& music);

signals:
    void backRequested();
    void importFilesToPlaylist(const QStringList& paths, int playlistId);
    void playPlaylistRequested(const QList<PlaylistSong>& songs, int index);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    bool handlePlaylistDropUrls(const QList<QUrl>& urls);
    bool ensureStoreReady();
    IPlaylistLibrary& repository();
    const IPlaylistLibrary& repository() const;
    void updateGridTitle();
    int desiredGridColumns() const;
    void refreshPlaylistGrid();
    void openPlaylist(int playlistId);
    int createPlaylist();
    bool addMusicToPlaylist(const Music& music, int playlistId);
    void showGridPage();
    void refreshSongList();
    QWidget* createPlaylistCard(const PlaylistInfo& info);
    QWidget* createAddPlaylistCard();
    QString copyCoverToPlaylistDir(const QString& sourcePath) const;
    PlaylistSong songFromLocalPath(const QString& path) const;
    PlaylistSong songFromMusic(const Music& music) const;
    void syncPlaylistToServer(const PlaylistInfo& info);
    void syncSongToServer(int playlistId, const PlaylistSong& song);

private:
    PlaylistStore m_store;
    IPlaylistLibrary* m_repository;

    QStackedWidget* m_stack;
    QWidget* m_gridPage;
    QLabel* m_gridTitle;
    QLabel* m_gridSubtitle;
    QScrollArea* m_scrollArea;
    QWidget* m_gridContent;
    QGridLayout* m_gridLayout;

    QWidget* m_detailPage;
    QLabel* m_detailCover;
    QLabel* m_detailTitle;
    QLabel* m_detailHint;
    QListWidget* m_songList;
    QLabel* m_emptySongs;
    QPushButton* m_backButton;
    QPushButton* m_playAllButton;
    QPushButton* m_deleteButton;

    int m_currentPlaylistId;
    int m_gridColumns;
    bool m_hasPendingMusic;
    Music m_pendingMusic;
};

#endif // PLAYLISTMODULEPAGE_H
