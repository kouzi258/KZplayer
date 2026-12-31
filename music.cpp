#include "music.h"
#include "library_core/lyricsidecar.h"
#include "user_data/userdataruntimecontext.h"
#include <QUuid>
#include "mediametadatareader.h"
#include <QDebug>
#include <QCoreApplication>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QThread>
#include <QEventLoop>
#include <QTimer>
#include <QObject>
#include <QSqlQuery>
#include <QSqlError>

namespace
{
QString baseNameFromUrl(const QUrl& url)
{
    if (!url.isLocalFile())
    {
        return url.fileName();
    }

    return QFileInfo(url.toLocalFile()).completeBaseName();
}
} // namespace

Music::Music()
    : isLike(false)
    , isHistory(false)
{

}

Music::Music(QUrl url)
    : isLike(false)
    , isHistory(false)
    , musicUrl(url)
{

    const QByteArray stableKey = url.toString(QUrl::FullyEncoded).toUtf8();
    musicId = QStringLiteral("local_") + QString::fromLatin1(QCryptographicHash::hash(stableKey, QCryptographicHash::Sha1).toHex());
    parseMediaMetaMusic();
}

void Music::setMusicId(const QString &musicId)
{
    this->musicId = musicId;
}

void Music::setLibraryEntryId(const QString& entryId)
{
    libraryEntryId = entryId;
}

void Music::setMusicName(const QString& musicName)
{
    this->musicName = musicName;
}

void Music::setMusicSinger(const QString& musicSinger)
{
    this->musicSinger = musicSinger;
}

void Music::setMusicAlbum(const QString& musicAlbumn)
{
    this->musicAlbumn = musicAlbumn;
}

void Music::setMusicDuration(qint64 duration)
{
    this->duration = duration;
}
void Music::setIsLike(bool isLike)
{
    this->isLike = isLike;
}

void Music::setIsHistory(bool isHistory)
{
    this->isHistory = isHistory;
}

void Music::setMusicUrl(QUrl musicUrl)
{
    this->musicUrl = musicUrl;
    if (musicUrl.isLocalFile())
    {
        localSource = true;
        downloadComplete = true;
    }
    else if (!musicUrl.isEmpty())
    {
        serverSource = true;
    }
}

void Music::setSourcePresence(bool local, bool server)
{ localSource = local; serverSource = server; }
void Music::setDownloadComplete(bool complete) { downloadComplete = complete; }
void Music::setFavoriteSyncState(const QString& state) { favoriteSyncState = state; }
bool Music::hasLocalSource() const { return localSource; }
bool Music::hasServerSource() const { return serverSource; }
bool Music::isDownloadComplete() const { return downloadComplete; }
QString Music::getFavoriteSyncState() const { return favoriteSyncState; }

QString Music::getMusicName()const
{
    return musicName;
}

QString Music::getMusicSinger()const
{
    return musicSinger;
}

QString Music::getMusicAlbum()const
{
    return musicAlbumn;
}

qint64 Music::getMusicDuration()const
{
    return duration;
}

bool Music::getIsLike()const
{
    return isLike;
}

bool Music::getIsHistory()const
{
    return isHistory;
}

QUrl Music::getMusicUrl()const
{
    return musicUrl;
}

QString Music::getMusicId() const
{
    return musicId;
}

QString Music::getLibraryEntryId() const
{
    return libraryEntryId;
}

QString Music::getLrcFilePath() const
{
    return musicUrl.isLocalFile() ? LyricSidecar::path(QFileInfo(musicUrl.toLocalFile())) : QString();
}

bool Music::InsertMusicToDB() const
{
    if (!UserDataRuntimeContext::canWrite())
    {
        return false;
    }

    QSqlQuery query;


    query.prepare("SELECT EXISTS (SELECT 1 FROM MusicInfo WHERE musicId = ?)");
    query.addBindValue(musicId);
    if(!query.exec())
    {
        qDebug()<<"查询失败: "<<query.lastError().text();
        return false;
    }

    if(query.next())
    {
        bool isExists = query.value(0).toBool();
        if(isExists)
        {

            query.prepare("UPDATE MusicInfo SET musicName = ?, musicSinger = ?, albumName = ?, musicUrl = ?,\
                          duration = ?, isLike = ?, isHistory = ? WHERE musicId = ?");
            query.addBindValue(musicName);
            query.addBindValue(musicSinger);
            query.addBindValue(musicAlbumn);
            query.addBindValue(musicUrl.toString(QUrl::FullyEncoded));
            query.addBindValue(duration);
            query.addBindValue(isLike? 1 : 0);
            query.addBindValue(isHistory? 1 : 0);
            query.addBindValue(musicId);
            if(!query.exec())
            {
                qDebug()<<"更新失败: "<<query.lastError().text();
                return false;
            }

            qDebug()<<"更新music信息: "<<musicName<<" "<<musicId;
        }
        else
        {

            query.prepare("INSERT INTO MusicInfo(musicId, musicName, musicSinger, albumName, musicUrl,\
                          duration, isLike, isHistory)\
                    VALUES(?,?,?,?,?,?,?,?)");
            query.addBindValue(musicId);
            query.addBindValue(musicName);
            query.addBindValue(musicSinger);
            query.addBindValue(musicAlbumn);
            query.addBindValue(musicUrl.toString(QUrl::FullyEncoded));
            query.addBindValue(duration);
            query.addBindValue(isLike ? 1 : 0);
            query.addBindValue(isHistory? 1 : 0);

            if(!query.exec())
            {
                qDebug()<<"插入失败: "<<query.lastError().text();
                return false;
            }

            qDebug()<<"插入music信息: "<<musicName<<" "<<musicId;
        }
        return true;
    }
    return false;
}

void Music::parseMediaMetaMusic()
{
    const QString fileName = musicUrl.isLocalFile()
        ? QFileInfo(musicUrl.toLocalFile()).completeBaseName()
        : musicUrl.fileName();

    if (musicUrl.isLocalFile())
    {
        musicName = fileName;

        int index = fileName.indexOf('-');
        if (index != -1)
        {
            musicSinger = fileName.mid(0, index).trimmed();
            musicName = fileName.mid(index + 1).trimmed();
        }
        else
        {
            musicSinger = "未知歌手";
        }

        musicAlbumn = "未知专辑";

        if (musicName.isEmpty())
        {
            musicName = "未知歌曲";
        }

        duration = 0;
    }
    else
    {
        // 在线音乐才依赖 VLC 解析元数据；本地音乐直接按文件名入库，避免同步探测阻塞添加流程。
        const MediaMetadata metadata =
            MediaMetadataReader::read(musicUrl, 5000);
        musicName = metadata.title;
        musicSinger = metadata.artist;
        musicAlbumn = metadata.album;
        duration = metadata.durationMs;
    }

    if (musicName.isEmpty()) musicName = "";
    if (musicSinger.isEmpty()) musicSinger = "";
    if (musicAlbumn.isEmpty()) musicAlbumn = "";

    qDebug() << "元数据获取结果 -" << "标题:" << musicName << "歌手:" << musicSinger << "专辑:" << musicAlbumn << "时长:" << duration;
}

void Music::setCoverUrl(const QString& url)
{
    this->coverUrl = url;
}

void Music::setLyricUrl(const QString& url)
{
    this->lyricUrl = url;
}

void Music::setDownloadUrl(const QString& url)
{
    this->downloadUrl = url;
}

void Music::setQuality(const QString& q)
{
    this->quality = q;
}

QString Music::getCoverUrl()const
{
    return coverUrl;
}

QString Music::getLyricUrl()const
{
    return lyricUrl;
}

QString Music::getDownloadUrl()const
{
    return downloadUrl;
}

QString Music::getQuality()const
{
    return quality;
}





