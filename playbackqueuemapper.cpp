#include "playbackqueuemapper.h"

#include <QCryptographicHash>

namespace
{
QString historyIdForItem(const PlaybackQueueItem& item)
{
    if (item.musicId.startsWith(QStringLiteral("history_")))
    {
        return item.musicId;
    }

    const QString sourceKey = item.musicId.isEmpty()
        ? QString::fromLatin1(
              QCryptographicHash::hash(
                  item.url.toString(QUrl::FullyEncoded).toUtf8(),
                  QCryptographicHash::Sha1)
                  .toHex())
        : item.musicId;
    return QStringLiteral("history_") + sourceKey;
}
}

PlaybackQueueItem PlaybackQueueMapper::fromMusic(
    const Music& music)
{
    PlaybackQueueItem item;
    item.musicId = music.getMusicId();
    item.libraryEntryId = music.getLibraryEntryId();
    item.title = music.getMusicName();
    item.artist = music.getMusicSinger();
    item.album = music.getMusicAlbum();
    item.url = music.getMusicUrl();
    item.coverUrl = music.getCoverUrl();
    item.lyricUrl = music.getLyricUrl();
    item.downloadUrl = music.getDownloadUrl();
    item.quality = music.getQuality();
    item.durationMs = music.getMusicDuration();
    item.history = music.getIsHistory();
    return item;
}

PlaybackQueueItem PlaybackQueueMapper::fromPlaylistSong(
    const PlaylistSong& song)
{
    PlaybackQueueItem item;
    item.musicId = song.musicId;
    item.libraryEntryId = song.libraryEntryId;
    item.title = song.title;
    item.artist = song.artist;
    item.album = song.album;
    item.url = QUrl::fromEncoded(song.sourceUrl.toUtf8());
    item.coverUrl = song.coverUrl;
    item.lyricUrl = song.lyricUrl;
    item.downloadUrl = song.downloadUrl;
    item.quality = song.quality;
    item.requestContextId = song.requestContextId;
    item.durationMs = song.durationMs;
    return item;
}

Music PlaybackQueueMapper::toHistoryMusic(
    const PlaybackQueueItem& item)
{
    Music music;
    music.setMusicId(historyIdForItem(item));
    music.setLibraryEntryId(item.libraryEntryId);
    music.setMusicName(item.title);
    music.setMusicSinger(item.artist);
    music.setMusicAlbum(item.album);
    music.setMusicDuration(item.durationMs);
    music.setMusicUrl(item.url);
    music.setCoverUrl(item.coverUrl);
    music.setLyricUrl(item.lyricUrl);
    music.setDownloadUrl(item.downloadUrl);
    music.setQuality(item.quality);
    music.setIsHistory(true);
    return music;
}
