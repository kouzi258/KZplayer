#ifndef PLAYBACKHISTORY_H
#define PLAYBACKHISTORY_H

#include "playbackqueue.h"

class CommonPage;
class MusicList;

class PlaybackHistory
{
public:
    void record(const PlaybackQueueItem& item, MusicList* historyList, CommonPage* historyPage) const;
};

#endif // PLAYBACKHISTORY_H
