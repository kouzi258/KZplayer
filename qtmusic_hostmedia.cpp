#include "qtmusic.h"

#include "qtmusicshell.h"
#include "library_core/librarycore.h"

#include <QDebug>

void QtMusic::onHostFavoriteProjectionChanged(
    const HostMediaTrack& track,
    bool liked)
{
    auto updateMatch =
        [liked, &track](MusicList& list) {
        auto it = list.findMusicByMusicId(
            track.mediaId);
        if (it != list.end())
        {
            it->setIsLike(liked);
            return true;
        }
        return false;
    };

    const bool localChanged =
        updateMatch(musicList);
    const bool recentChanged =
        updateMatch(recentMusicList);

    if (libraryCore && libraryCore->isReady()
        && (localChanged || recentChanged))
    {
        QString error;
        if (!libraryCore->setFavorite(track.mediaId, liked, &error))
        {
            qWarning() << "Unable to persist host favorite projection:" << error;
            reloadLibraryProjections();
            return;
        }
    }

    if (!localChanged && !recentChanged)
    {
        auto projected =
            externalFavoriteMusicList.findMusicByMusicId(
                track.mediaId);
        if (projected == externalFavoriteMusicList.end())
        {
            if (liked)
            {
                Music music;
                music.setMusicId(track.mediaId);
                music.setMusicName(track.title);
                music.setMusicSinger(track.artist);
                music.setMusicAlbum(track.album);
                music.setMusicDuration(track.durationMs);
                music.setMusicUrl(track.streamUrl);
                music.setDownloadUrl(
                    track.downloadUrl.toString());
                music.setCoverUrl(track.coverUrl);
                music.setLyricUrl(track.lyricUrl);
                music.setQuality(track.quality);
                music.setIsLike(true);
                externalFavoriteMusicList.append(music);
            }
        }
        else
        {
            projected->setIsLike(liked);
        }
    }

    if (localChanged)
    {
        ui->localPage->reFresh(musicList);
    }
    if (recentChanged)
    {
        ui->recentPage->reFresh(recentMusicList);
    }
    refreshLikePage();
}
