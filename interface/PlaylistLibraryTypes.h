#ifndef PLAYLISTLIBRARYTYPES_H
#define PLAYLISTLIBRARYTYPES_H

#include <QString>

struct PlaylistInfo
{
    int id = -1;
    QString name;
    QString description;
    QString coverPath;
    QString createdAt;
    QString updatedAt;
};

struct PlaylistSong
{
    QString musicId;
    QString libraryEntryId;
    QString title;
    QString artist;
    QString album;
    QString sourceUrl;
    QString coverUrl;
    QString lyricUrl;
    QString downloadUrl;
    QString quality;
    QString requestContextId;
    qint64 durationMs = 0;
    int position = 0;
    QString addedAt;
};

#endif // PLAYLISTLIBRARYTYPES_H
