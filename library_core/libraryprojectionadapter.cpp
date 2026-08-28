#include "libraryprojectionadapter.h"

Music LibraryProjectionAdapter::toMusic(const LibraryTrack& track)
{
    Music music;
    music.setMusicId(track.assetId);
    music.setLibraryEntryId(track.entryId);
    music.setMusicName(track.title);
    music.setMusicSinger(track.artist);
    music.setMusicAlbum(track.album);
    music.setMusicDuration(track.durationMs);
    music.setMusicUrl(track.sourceUrl);
    music.setCoverUrl(track.coverUrl);
    music.setLyricUrl(track.lyricUrl);
    music.setQuality(track.quality);
    music.setIsLike(track.favorite);
    music.setIsHistory(track.playedAt.isValid());
    return music;
}

MusicList LibraryProjectionAdapter::toMusicList(
    const QList<LibraryTrack>& tracks)
{
    MusicList result;
    for (const LibraryTrack& track : tracks)
    {
        result.append(toMusic(track));
    }
    return result;
}
