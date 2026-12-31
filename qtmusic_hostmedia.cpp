#include "qtmusic.h"

#include "qtmusicshell.h"

void QtMusic::onHostFavoriteProjectionChanged(
    const HostMediaTrack& track,
    bool liked)
{
    const auto id = track.mediaId;
    clearPendingFavorite(id);
    const auto historyId = QStringLiteral("history_") + id;
    const bool local = musicList.setLiked(id, liked);
    const bool recent = recentMusicList.setLiked(id, liked);
    const bool legacyRecent = recentMusicList.setLiked(historyId, liked);
    const bool external = externalFavoriteMusicList.setLiked(id, liked);
    if (liked && !local && !recent && !legacyRecent && !external) {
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

    if (local) ui->localPage->updateFavorite(id, liked);
    if (recent) ui->recentPage->updateFavorite(id, liked);
    if (legacyRecent) ui->recentPage->updateFavorite(historyId, liked);
    if (ui->stackedWidget->currentWidget() == ui->likePage) {
        if (liked) refreshLikePage();
        else ui->likePage->updateFavorite(id, false);
    }
}
