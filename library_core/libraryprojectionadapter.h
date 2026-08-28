#ifndef LIBRARYPROJECTIONADAPTER_H
#define LIBRARYPROJECTIONADAPTER_H

#include "librarytypes.h"

#include "music.h"
#include "musiclist.h"

class LibraryProjectionAdapter final
{
public:
    static Music toMusic(const LibraryTrack& track);
    static MusicList toMusicList(const QList<LibraryTrack>& tracks);
};

#endif // LIBRARYPROJECTIONADAPTER_H
