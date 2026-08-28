#ifndef PLAYBACKQUEUEMAPPER_H
#define PLAYBACKQUEUEMAPPER_H

#include "music.h"
#include "playbackqueue.h"
#include "playlist_module/playliststore.h"

class PlaybackQueueMapper
{
public:
    static PlaybackQueueItem fromMusic(const Music& music);
    static PlaybackQueueItem fromPlaylistSong(
        const PlaylistSong& song);
    static Music toHistoryMusic(
        const PlaybackQueueItem& item);
};

#endif // PLAYBACKQUEUEMAPPER_H
