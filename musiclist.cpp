#include "musiclist.h"
#include "user_data/userdataruntimecontext.h"
#include <QFileInfo>
#include <QSet>
#include <QMimeDatabase>
#include <QDebug>
#include <QSqlQuery>
#include <QSqlError>
#include <QUrl>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>

MusicList::MusicList()
{

}

void MusicList::addMusicsByUrl(const QList<QUrl> &musicUrls)
{
    for(auto e : musicUrls)
    {

        #if 0
        auto it = begin();
        for(; it != end(); ++it)
        {
            if(it->getMusicUrl() == e)
            {
                break;
            }
        }

        if(it != end())
        {
            continue;
        }

        #endif

        QString musicPath = e.toLocalFile();
        if(musicPaths.contains(musicPath))
            continue;

        musicPaths.insert(musicPath);

        
        QMimeDatabase mimeDB;
        QMimeType mimeType = mimeDB.mimeTypeForFile(e.toLocalFile());
        QString mime = mimeType.name();

        // 接受所有以 audio/ 开头的 MIME，或通过扩展名做后备判断
        QString suffix = QFileInfo(e.toLocalFile()).suffix().toLower();
        QSet<QString> allowedExt = {"mp3", "flac", "wav", "m4a", "ogg", "aac", "wma"};

        if (mime.startsWith("audio/") || allowedExt.contains(suffix))
        {
            Music music(e);
            musicList.push_back(music);
        }
    }
}

void MusicList::scanFromFolder(const QString& folderPath)
{
    QDir folder(folderPath);
    if (!folder.exists())
    {
        return;
    }

    const QStringList filters = {QStringLiteral("*.mp3"), QStringLiteral("*.flac"), QStringLiteral("*.wav"),
                                 QStringLiteral("*.m4a"), QStringLiteral("*.ogg"), QStringLiteral("*.aac"),
                                 QStringLiteral("*.wma"), QStringLiteral("*.mpga")};
    QDirIterator iterator(folderPath, filters, QDir::Files, QDirIterator::Subdirectories);
    QList<QUrl> urls;
    while (iterator.hasNext())
    {
        urls.append(QUrl::fromLocalFile(iterator.next()));
    }
    addMusicsByUrl(urls);
}

iterator MusicList::findMusicByMusicId(const QString &musicId)
{
    for(auto it = begin(); it != end(); ++it)
    {
        if(it->getMusicId() == musicId)
            return it;
    }

    return end();
}

iterator MusicList::begin()
{
    return musicList.begin();
}

iterator MusicList::end()
{
    return musicList.end();
}

void MusicList::readFromDB(bool historyOnly)
{
    QSqlQuery query;
    if (historyOnly)
    {
        query.prepare("SELECT musicId, musicName, musicSinger, albumName, musicUrl,\
                          duration, isLike, isHistory FROM MusicInfo WHERE isHistory = 1 OR musicId LIKE 'history_%'");
    }
    else
    {
        query.prepare("SELECT musicId, musicName, musicSinger, albumName, musicUrl,\
                          duration, isLike, isHistory FROM MusicInfo WHERE (isHistory = 0 OR isHistory IS NULL) AND musicId NOT LIKE 'history_%'");
    }
    if(!query.exec())
    {
        qDebug()<<"数据库查询失败:"<<query.lastError().text();
        return;
    }

    while(query.next())
    {
        const QString storedUrlText = query.value(4).toString();
        QUrl storedUrl(storedUrlText);
        if (!storedUrl.isValid() || (storedUrl.scheme().isEmpty() && QFileInfo(storedUrlText).exists()))
        {
            storedUrl = QUrl::fromLocalFile(storedUrlText);
        }

        const QString musicId = query.value(0).toString();
        const QString localPath = storedUrl.toLocalFile();
        if (!historyOnly && !localPath.isEmpty() && !QFileInfo::exists(localPath))
        {
            if (UserDataRuntimeContext::canWrite())
            {
                QSqlQuery deleteQuery;
                deleteQuery.prepare("DELETE FROM MusicInfo WHERE musicId = ?");
                deleteQuery.addBindValue(musicId);
                if (!deleteQuery.exec())
                {
                    qDebug() << "删除失效本地歌曲失败:" << deleteQuery.lastError().text();
                }
            }
            continue;
        }

        Music music;
        music.setMusicId(musicId);
        music.setMusicName(query.value(1).toString());
        music.setMusicSinger(query.value(2).toString());
        music.setMusicAlbum(query.value(3).toString());
        music.setMusicUrl(storedUrl);
        music.setMusicDuration(query.value(5).toLongLong());
        music.setIsLike(query.value(6).toBool());
        music.setIsHistory(query.value(7).toBool());

        auto it = findMusicByMusicId(music.getMusicId());
        if (it != end())
        {
            *it = music;
        }
        else
        {
            musicList.push_back(music);
        }

        if (!localPath.isEmpty())
        {
            musicPaths.insert(localPath);
        }
    }
}

void MusicList::writeToDB()
{
    if (!UserDataRuntimeContext::canWrite())
    {
        return;
    }

    for(auto music : musicList)
    {
        music.InsertMusicToDB();
    }
}

void MusicList::clear()
{
    musicList.clear();
    musicPaths.clear();
}

void MusicList::append(const Music& music)
{
    musicList.append(music);
}

void MusicList::touchHistory(const Music& music)
{
    Music historyMusic = music;
    historyMusic.setIsHistory(true);

    for (auto it = musicList.begin(); it != musicList.end(); ++it)
    {
        if (it->getMusicId() == historyMusic.getMusicId())
        {
            musicList.erase(it);
            break;
        }
    }

    musicList.append(historyMusic);
    const QString localPath = historyMusic.getMusicUrl().toLocalFile();
    if (!localPath.isEmpty())
    {
        musicPaths.insert(localPath);
    }
}

bool MusicList::containsLocalPath(const QString& filePath) const
{
    return musicPaths.contains(filePath);
}


