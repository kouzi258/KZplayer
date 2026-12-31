#ifndef MUSIC_H
#define MUSIC_H


#include <QString>
#include<QUrl>

class Music
{
public:
    Music();
    Music(QUrl url);
    void setMusicId(const QString& musicId);
    void setLibraryEntryId(const QString& entryId);
    void setMusicName(const QString& musicName);
    void setMusicSinger(const QString& musicSinger);
    void setMusicAlbum(const QString& musicAlbumn);
    void setMusicDuration(qint64 duration);
    void setIsLike(bool isLike);
    void setIsHistory(bool isHistory);
    void setMusicUrl(QUrl musicUrl);

    QString getMusicName()const;
    QString getMusicSinger()const;
    QString getMusicAlbum()const;
    qint64 getMusicDuration()const;
    bool getIsLike()const;
    bool getIsHistory()const;
    QUrl getMusicUrl()const;
    QString getMusicId()const;
    QString getLibraryEntryId()const;

    // 在线音乐扩展字段
    void setCoverUrl(const QString& url);
    void setLyricUrl(const QString& url);
    void setDownloadUrl(const QString& url);
    void setQuality(const QString& q);
    QString getCoverUrl()const;
    QString getLyricUrl()const;
    QString getDownloadUrl()const;
    QString getQuality()const;
    void setSourcePresence(bool localSource, bool serverSource);
    void setDownloadComplete(bool complete);
    void setFavoriteSyncState(const QString& state);
    bool hasLocalSource() const;
    bool hasServerSource() const;
    bool isDownloadComplete() const;
    QString getFavoriteSyncState() const;

    QString getLrcFilePath()const;
    bool InsertMusicToDB() const;

private:
    void parseMediaMetaMusic();

private:
    QString musicId;
    QString libraryEntryId;
    QString musicName;
    QString musicSinger;
    QString musicAlbumn;
    qint64 duration = 0;
    bool isLike;
    bool isHistory;
    QUrl musicUrl;
    
    // 在线音乐字段
    QString coverUrl;
    QString lyricUrl;
    QString downloadUrl;
    QString quality;
    bool localSource = false;
    bool serverSource = false;
    bool downloadComplete = false;
    QString favoriteSyncState = QStringLiteral("local_only");
};

#endif // MUSIC_H
