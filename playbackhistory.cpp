#include "playbackhistory.h"

#include "commonpage.h"
#include "musiclist.h"
#include "playbackqueuemapper.h"

void PlaybackHistory::record(const PlaybackQueueItem& item, MusicList* historyList, CommonPage* historyPage) const
{
    if (!historyList || item.url.isEmpty())
    {
        return;
    }

    historyList->touchHistory(
        PlaybackQueueMapper::toHistoryMusic(item));
    historyList->writeToDB();

    if (historyPage)
    {
        historyPage->reFresh(*historyList);
    }
}
