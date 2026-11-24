#ifndef COMMONPAGE_H
#define COMMONPAGE_H

#include "themeawarewidget.h"
#include "musiclist.h"
#include <QSet>

class QLabel;
class QListWidget;
class QPushButton;
class ThemedIconButton;
class QComboBox;

enum PageType
{
    LIKE_PAGE,      // 我喜欢页面
    LOCAL_PAGE,     // 本地下载页面
    HISTORY_PAGE,   // 最近播放页面
    ONLINE_PAGE     // 在线音乐馆页面
};

class CommonPage : public ThemeAwareWidget
{
    Q_OBJECT

public:
    explicit CommonPage(QWidget *parent = nullptr);
    ~CommonPage();

    void setMusicListType(PageType pageType);
    void setCommonPageUI(const QString& text, const QString& imagePath);
    void addMusicToMusicPage(MusicList& musicList);
    void reFresh(MusicList& musicList);
    MusicList visibleMusicList();
    void setMvAssets(const QSet<QString>& assets) { m_mvAssets = assets; }

    // 将歌曲添加到播放列表中
    void setMusicImage(QPixmap pixmap);

    QString getMusicIdByIndex(int index);

signals:
    void updataLikeMusic(bool isLike, const QString& musicId);
    void playAll(PageType);
    void playMusicByIndex(CommonPage*, int);
    void downloadRequested(const QUrl& url, const QString& musicId);
    void addToPlaylistRequested(const QString& musicId);
    void mvRequested(const QString& musicId);
    void keepFavoriteOnDeviceRequested(const QString& musicId);
    void hideFavoriteOnDeviceRequested(const QString& musicId);
    void localAudioExtracted(const QString& filePath);

private slots:
    void on_extractAudioBtn_clicked();

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QLabel* m_titleLabel;
    QLabel* m_coverLabel;
    QLabel* m_albumHeader = nullptr;
    QLabel* m_emptyState = nullptr;
    ThemedIconButton* m_playAllButton;
    QPushButton* m_extractAudioButton;
    QListWidget* m_musicListWidget;
    QComboBox* m_favoriteFilter;
    MusicList m_currentMusicList;
    QSet<QString> m_mvAssets;

    PageType pageType;   // 保存该页面的类别说明
    QVector<QString> musicOfPage;  // 保存pageType对应页面的歌曲ID
};

#endif // COMMONPAGE_H
