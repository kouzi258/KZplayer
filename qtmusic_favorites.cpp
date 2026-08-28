#include "qtmusic.h"

#include "interface/PluginEvents.h"
#include "plugincore.h"
#include "qtmusicshell.h"
#include "library_core/librarycore.h"
#include "library_core/libraryprojectionadapter.h"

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
        if (!libraryCore->setFavorite(musicId, liked, &error))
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
        QVariantMap payload{
            {QStringLiteral("mediaId"),
             external->getMusicId()},
            {QStringLiteral("title"),
             external->getMusicName()},
            {QStringLiteral("artist"),
             external->getMusicSinger()},
            {QStringLiteral("album"),
             external->getMusicAlbum()},
            {QStringLiteral("streamUrl"),
             external->getMusicUrl().toString()},
            {QStringLiteral("downloadUrl"),
             external->getDownloadUrl()},
            {QStringLiteral("coverUrl"),
             external->getCoverUrl()},
            {QStringLiteral("lyricUrl"),
             external->getLyricUrl()},
            {QStringLiteral("quality"),
             external->getQuality()},
            {QStringLiteral("durationMs"),
             external->getMusicDuration()},
            {QStringLiteral("liked"), liked}};
        if (corePluginAdapter
            && corePluginAdapter->eventManager())
        {
            corePluginAdapter->eventManager()->publish(
                PluginEvents::OnlineFavoriteRequested,
                payload);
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
