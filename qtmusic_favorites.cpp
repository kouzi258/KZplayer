#include "qtmusic.h"

#include "qtmusicshell.h"
#include "library_core/librarycore.h"
#include "library_core/libraryprojectionadapter.h"
#include "library_core/libraryuserdatacoordinator.h"
#include "user_data/userdataruntimecontext.h"

#include <QDebug>
#include <QDeadlineTimer>
#include <QTimer>
#include <QToolTip>

void QtMusic::refreshLikePage()
{
    // Load this projection when entering the page, including navigation via Back.
    if (ui->stackedWidget->currentWidget() != ui->likePage) return;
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
    for (const Music& music : externalFavoriteMusicList)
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
            combined.setLiked(music.getMusicId(), true);
        }
    }
    ui->likePage->reFresh(combined);
}

void QtMusic::clearPendingFavorite(const QString& id)
{
    if (auto* timer = favoriteRetries.take(id)) {
        timer->stop();
        timer->deleteLater();
        for (auto* page : {ui->localPage, ui->likePage, ui->recentPage})
            page->setFavoritePending(id, false);
    }
}

void QtMusic::updateLikeMusicAndPage(
    bool liked,
    const QString& musicId)
{
    const bool useLibrary = libraryCore && libraryCore->isReady();
    HostMediaTrack track;
    track.mediaId = musicId;
    // Only the legacy database gives recent entries a separate ID.
    if (!useLibrary && musicId.startsWith(QStringLiteral("history_"))
        && musicList.findMusicByMusicId(musicId) == musicList.end())
        track.mediaId = musicId.mid(8);

    if (useLibrary && libraryUserDataCoordinator) {
        if (favoriteRetries.contains(musicId)) return;
        // Do not block the event loop waiting for a scan's SQLite transaction.
        // Retry only the lock acquisition, within the usual 3 s busy timeout.
        const auto account = libraryUserDataCoordinator->accountId();
        const auto attempt = [this, track, liked, account, deadline = QDeadlineTimer(3000)] {
            if (libraryUserDataCoordinator->accountId() != account) {
                clearPendingFavorite(track.mediaId);
                return true;
            }
            QString error;
            const auto result = libraryUserDataCoordinator->trySetFavorite(track, liked, &error);
            if (result == FavoriteWriteResult::Busy && !deadline.hasExpired()) return false;
            if (result == FavoriteWriteResult::Saved) {
                onHostFavoriteProjectionChanged(track, liked);
            } else {
                clearPendingFavorite(track.mediaId);
                qWarning() << "Unable to update LibraryCore favorite:" << error;
                if (isActiveWindow())
                    QToolTip::showText(QCursor::pos(), tr("收藏未保存，请稍后重试"), this);
            }
            return true;
        };
        if (attempt()) return;
        auto* timer = new QTimer(this);
        favoriteRetries.insert(musicId, timer);
        for (auto* page : {ui->localPage, ui->likePage, ui->recentPage})
            page->setFavoritePending(musicId, true);
        connect(timer, &QTimer::timeout, this, attempt);
        timer->start(50);
        return;
    }

    if (useLibrary) {
        QString error;
        if (!libraryCore->setFavorite(track.mediaId, liked, &error)) {
            qWarning() << "Unable to update LibraryCore favorite:" << error;
            return;
        }
    } else {
        // Legacy MusicInfo writes are per song too. InsertMusicToDB keeps the
        // existing read-only/session guard and insert-or-update behavior.
        if (!UserDataRuntimeContext::canWrite()) return;
        auto db = QSqlDatabase::database();
        if (!db.isOpen() || !db.transaction()) return;
        auto store = [liked](const MusicList& list, const QString& id) {
            const auto it = list.findMusicByMusicId(id);
            if (it == list.end()) return true;
            Music changed = *it;
            changed.setIsLike(liked);
            return changed.InsertMusicToDB();
        };
        if (!store(musicList, track.mediaId)
            || !store(recentMusicList, QStringLiteral("history_") + track.mediaId)
            || !store(recentMusicList, track.mediaId)
            || !db.commit()) {
            db.rollback();
            return;
        }
    }

    onHostFavoriteProjectionChanged(track, liked);
}
