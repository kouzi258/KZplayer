#include "hostmediaactionsadapter.h"

#include "downloadruntime.h"
#include "playbackcoordinator.h"
#include "playbackqueue.h"
#include "library_core/libraryuserdatacoordinator.h"

HostMediaActionsAdapter::HostMediaActionsAdapter(
    PlaybackCoordinator* playback,
    DownloadRuntime* downloads,
    QObject* parent)
    : HostMediaActionsAdapter(playback, downloads, nullptr, parent)
{
}

HostMediaActionsAdapter::HostMediaActionsAdapter(
    PlaybackCoordinator* playback,
    DownloadRuntime* downloads,
    LibraryUserDataCoordinator* userData,
    QObject* parent)
    : QObject(parent)
    , m_playback(playback)
    , m_downloads(downloads)
    , m_userData(userData)
{
}

bool HostMediaActionsAdapter::playQueue(
    const QList<HostMediaTrack>& tracks,
    int startIndex,
    QString* errorString)
{
    if (!m_playback)
    {
        if (errorString)
        {
            *errorString =
                tr("播放协调器不可用");
        }
        return false;
    }
    if (tracks.isEmpty()
        || startIndex < 0
        || startIndex >= tracks.size())
    {
        if (errorString)
        {
            *errorString =
                tr("播放队列或起始位置无效");
        }
        return false;
    }

    QVector<PlaybackQueueItem> queue;
    queue.reserve(tracks.size());
    int playableStartIndex = -1;
    for (int index = 0; index < tracks.size(); ++index)
    {
        const HostMediaTrack& track = tracks.at(index);
        if (!track.isPlayable())
        {
            continue;
        }
        if (index == startIndex)
        {
            playableStartIndex = queue.size();
        }
        PlaybackQueueItem item;
        item.musicId = track.mediaId;
        item.title = track.title;
        item.artist = track.artist;
        item.album = track.album;
        item.url = track.streamUrl;
        item.downloadUrl =
            track.downloadUrl.toString();
        item.coverUrl = track.coverUrl;
        item.lyricUrl = track.lyricUrl;
        item.quality = track.quality;
        item.requestedQualityProfile =
            track.requestedQualityProfile;
        item.requestContextId = track.requestContextId;
        item.durationMs = track.durationMs;
        queue.append(item);
    }

    if (queue.isEmpty())
    {
        if (errorString)
        {
            *errorString =
                tr("队列中没有可播放项目");
        }
        return false;
    }

    if (playableStartIndex < 0)
    {
        if (errorString)
        {
            *errorString =
                tr("所选歌曲没有可用的播放地址");
        }
        return false;
    }

    m_playback->replaceQueue(
        queue,
        playableStartIndex);
    return true;
}

bool HostMediaActionsAdapter::download(
    const HostMediaTrack& track,
    QString* errorString)
{
    if (!m_downloads)
    {
        if (errorString)
        {
            *errorString =
                tr("下载运行时不可用");
        }
        return false;
    }
    return m_downloads->enqueue(
        track,
        errorString);
}

bool HostMediaActionsAdapter::setFavoriteProjection(
    const HostMediaTrack& track,
    bool liked,
    QString* errorString)
{
    if (track.mediaId.trimmed().isEmpty())
    {
        if (errorString)
        {
            *errorString =
                tr("收藏项目缺少媒体 ID");
        }
        return false;
    }
    if (m_userData && !m_userData->setFavorite(track, liked, errorString))
    {
        return false;
    }
    emit favoriteProjectionChanged(track, liked);
    return true;
}
