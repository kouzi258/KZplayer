#ifndef LISTITEMBOX_H
#define LISTITEMBOX_H

#include <QUrl>
#include <QWidget>

class QEnterEvent;
class QContextMenuEvent;
class QLabel;
class ThemedIconButton;
class QPushButton;

class ListItemBox : public QWidget
{
    Q_OBJECT

public:
    explicit ListItemBox(QWidget* parent = nullptr);
    ~ListItemBox() override;

    static constexpr int RowHeight = 56;
    void setMusicId(const QString& id);
    void setFavoritePending(bool pending);
    QString musicId() const { return m_musicId; }
    void setMusicName(const QString& musicName);
    static int numberColumnWidth(int count);
    void setTrackDetails(int number, qint64 durationMs, int count = 0);
    void setMusicSinger(const QString& musicSinger);
    void setMusicAlbum(const QString& musicAlbum);
    void setLikeMusic(bool isLike);

    void setShowLikeBtn(bool show);
    void setShowDownloadBtn(bool show);
    void setShowAddPlaylistBtn(bool show);
    void setShowExtractAudioBtn(bool show);
    void setShowLogoLabel(bool show);
    void setSourceTag(bool isOnline);
    void setFavoritePresentation(bool favorite,
                                 bool hasLocalSource,
                                 bool hasServerSource,
                                 bool downloadComplete,
                                 const QString& syncState);
    void setDownloadUrl(const QUrl& url);
    void setShowMvButton(bool show);
    QSize sizeHint() const override;

signals:
    void setIsLike(bool isLike);
    void downloadRequested(const QUrl& url);
    void addToPlaylistRequested();
    void mvRequested();
    void keepFavoriteOnDeviceRequested();
    void hideFavoriteOnDeviceRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void onLikeButtonClicked();
    void updateLikeIcon();

private:
    QLabel* m_nameLabel;
    QLabel* m_singerLabel;
    QLabel* m_albumLabel;
    QLabel* m_sourceLabel;
    QLabel* m_number;
    QLabel* m_duration;
    ThemedIconButton* m_likeButton;
    ThemedIconButton* m_downloadButton;
    ThemedIconButton* m_addPlaylistButton;
    ThemedIconButton* m_mvButton;
    bool m_isLike = false;
    bool m_hovered = false;
    bool m_hasFavoriteContext = false;
    QString m_musicId;
    QUrl m_downloadUrl;
};

#endif // LISTITEMBOX_H
