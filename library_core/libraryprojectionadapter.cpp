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
    music.setDownloadUrl(track.downloadUrl.toString());
    music.setQuality(track.quality);
    music.setIsLike(track.favorite);
    music.setIsHistory(track.playedAt.isValid());
    music.setSourcePresence(track.hasLocalSource, track.hasServerSource);
    music.setDownloadComplete(track.downloadComplete);
    music.setFavoriteSyncState(track.favoriteSyncState);
    return music;
}

MusicList LibraryProjectionAdapter::toMusicList(
    const QList<LibraryTrack>& tracks)
{
    MusicList result;
    for (const LibraryTrack& track : tracks)
    {
        auto existing = result.findMusicByMusicId(track.assetId);
        if (existing == result.end())
        {
            result.append(toMusic(track));
            continue;
        }
        Music merged = *existing;
        merged.setSourcePresence(
            merged.hasLocalSource() || track.hasLocalSource,
            merged.hasServerSource() || track.hasServerSource);
        merged.setDownloadComplete(
            merged.isDownloadComplete() || track.downloadComplete);
        if (!merged.getMusicUrl().isLocalFile() && track.sourceUrl.isLocalFile())
        {
            merged.setMusicUrl(track.sourceUrl);
            merged.setLibraryEntryId(track.entryId);
        }
        if (merged.getDownloadUrl().isEmpty() && track.downloadUrl.isValid())
            merged.setDownloadUrl(track.downloadUrl.toString());
        result.upsert(merged);
    }
    return result;
}
