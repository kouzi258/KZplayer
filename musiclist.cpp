#include "musiclist.h"
#include "user_data/userdataruntimecontext.h"
#include "library_core/audioformats.h"
#include <atomic>
#include <QSet>
#include <QMimeDatabase>
#include <QDebug>
#include <QSqlQuery>
#include <QSqlError>
#include <QUrl>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>

void MusicList::catalogChanged()
{
    // Copies share a revision until an edit. Independently rebuilt lists must
    // differ even when they contain the same number of rows.
    static std::atomic<quint64> next{1};
    m_revision = next.fetch_add(1, std::memory_order_relaxed);
}

void MusicList::addMusicsByUrl(const QList<QUrl> &musicUrls)
{
    for(auto e : musicUrls)
    {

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
            append(music);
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

    QDirIterator iterator(folderPath, AudioFormats::nameFilters(), QDir::Files, QDirIterator::Subdirectories);
    QList<QUrl> urls;
    while (iterator.hasNext())
    {
        urls.append(QUrl::fromLocalFile(iterator.next()));
    }
    addMusicsByUrl(urls);
}

MusicList::const_iterator MusicList::findMusicByMusicId(const QString& musicId) const
{
    const auto row = m_byId.value(musicId, -1);
    return row < 0 ? end() : begin() + row;
}

bool MusicList::setLiked(const QString& musicId, bool liked)
{
    const auto row = m_byId.value(musicId, -1);
    if (row < 0) return false;
    if (musicList.at(row).getIsLike() != liked)
        musicList[row].setIsLike(liked);
    return true;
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

        upsert(music);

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
    m_byId.clear();
    musicPaths.clear();
    m_revision = 0;
}

void MusicList::append(const Music& music)
{
    const QString id = music.getMusicId();
    // Preserve first-match lookup for repeated items in playback projections.
    if (!m_byId.contains(id)) m_byId.insert(id, musicList.size());
    musicList.append(music);
    catalogChanged();
}

void MusicList::upsert(const Music& music)
{
    const auto row = m_byId.value(music.getMusicId(), -1);
    if (row < 0) {
        append(music);
        return;
    }
    musicList[row] = music;
    catalogChanged();
}

void MusicList::touchHistory(const Music& music)
{
    Music historyMusic = music;
    historyMusic.setIsHistory(true);

    const auto row = m_byId.value(historyMusic.getMusicId(), -1);
    if (row >= 0) {
        musicList.removeAt(row);
        m_byId.remove(historyMusic.getMusicId());
        // Reindex just the shifted suffix. Earlier duplicates keep precedence.
        for (auto i = musicList.size(); i > row; --i) {
            const auto id = musicList.at(i - 1).getMusicId();
            if (m_byId.value(id, row) >= row) m_byId.insert(id, i - 1);
        }
    }

    append(historyMusic);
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


