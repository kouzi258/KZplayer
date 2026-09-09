#include "qtmusic.h"

#include "qtmusicshell.h"
#include "library_core/librarycore.h"
#include "library_core/libraryprojectionadapter.h"
#include "library_core/libraryuserdatacoordinator.h"

#include <QDebug>

void QtMusic::refreshLikePage()
{
    MusicList combined = musicList;
    if (libraryCore && libraryCore->isReady())
    {
        QString error;
        const QList<LibraryTrack> favorites = libraryCore->tracks(
            LibraryView::Favorites,
            &error);
        if (error.isEmpty())
        {
            combined = LibraryProjectionAdapter::toMusicList(favorites);
        }
        else
        {
            qWarning() << "Unable to refresh favorites projection:" << error;
        }
    }
    for (Music& music : externalFavoriteMusicList)
    {
        if (!music.getIsLike()
            || music.getMusicId().isEmpty())
        {
            continue;
        }
        auto existing =
            combined.findMusicByMusicId(
                music.getMusicId());
        if (existing == combined.end())
        {
            combined.append(music);
        }
        else
        {
            existing->setIsLike(true);
        }
    }
    ui->likePage->reFresh(combined);
}

void QtMusic::updateLikeMusicAndPage(
    bool liked,
    const QString& musicId)
{
    bool localChanged = false;
    bool recentChanged = false;

    auto local =
        musicList.findMusicByMusicId(musicId);
    auto recent =
        recentMusicList.findMusicByMusicId(
            QStringLiteral("history_") + musicId);
    if (recent == recentMusicList.end())
    {
        recent = recentMusicList.findMusicByMusicId(musicId);
    }

    const bool libraryOwnedTrack = libraryCore
        && libraryCore->isReady()
        && (local != musicList.end() || recent != recentMusicList.end());
    if (libraryOwnedTrack)
    {
        QString error;
        HostMediaTrack track;
        track.mediaId = musicId;
        const bool stored = libraryUserDataCoordinator
            ? libraryUserDataCoordinator->setFavorite(track, liked, &error)
            : libraryCore->setFavorite(musicId, liked, &error);
        if (!stored)
        {
            qWarning() << "Unable to update LibraryCore favorite:" << error;
            return;
        }
    }

    if (local != musicList.end())
    {
        local->setIsLike(liked);
        localChanged = true;
    }

    if (recent != recentMusicList.end())
    {
        recent->setIsLike(liked);
        recentChanged = true;
    }

    auto external =
        externalFavoriteMusicList
            .findMusicByMusicId(musicId);
    if (external
        != externalFavoriteMusicList.end())
    {
        if (!libraryOwnedTrack && libraryUserDataCoordinator)
        {
            HostMediaTrack track;
            track.mediaId = external->getMusicId();
            track.title = external->getMusicName();
            track.artist = external->getMusicSinger();
            track.album = external->getMusicAlbum();
            track.streamUrl = external->getMusicUrl();
            track.downloadUrl = QUrl(external->getDownloadUrl());
            track.coverUrl = external->getCoverUrl();
            track.lyricUrl = external->getLyricUrl();
            track.quality = external->getQuality();
            track.durationMs = external->getMusicDuration();
            QString error;
            if (!libraryUserDataCoordinator->setFavorite(track, liked, &error))
            {
                qWarning() << "Unable to update synchronized favorite:" << error;
                return;
            }
        }
        external->setIsLike(liked);
    }

    if (libraryOwnedTrack && (localChanged || recentChanged))
    {
        reloadLibraryProjections();
        return;
    }
    if (localChanged)
    {
        musicList.writeToDB();
    }
    if (recentChanged)
    {
        recentMusicList.writeToDB();
    }
    refreshLikePage();
    ui->localPage->reFresh(musicList);
    ui->recentPage->reFresh(recentMusicList);
}
