#ifndef IPLAYLISTLIBRARY_H
#define IPLAYLISTLIBRARY_H

#include "PlaylistLibraryTypes.h"

#include <QList>
#include <QtPlugin>

class IPlaylistLibrary
{
public:
    virtual ~IPlaylistLibrary() = default;

    virtual QString lastError() const = 0;
    virtual QList<PlaylistInfo> allPlaylists() const = 0;
    virtual QList<PlaylistSong> songsOfPlaylist(int playlistId) const = 0;
    virtual bool createPlaylist(const QString& name,
                                const QString& description = QString(),
                                const QString& coverPath = QString()) = 0;
    virtual bool renamePlaylist(int playlistId, const QString& newName) = 0;
    virtual bool updatePlaylistDescription(int playlistId, const QString& description) = 0;
    virtual bool updatePlaylistCover(int playlistId, const QString& coverPath) = 0;
    virtual bool deletePlaylist(int playlistId) = 0;
    virtual bool addSongToPlaylist(int playlistId, const PlaylistSong& song) = 0;
    virtual bool removeSongFromPlaylist(int playlistId, const QString& musicId) = 0;
};

#define IPLAYLISTLIBRARY_IID "com.qtmusic.IPlaylistLibrary/1.0"
Q_DECLARE_INTERFACE(IPlaylistLibrary, IPLAYLISTLIBRARY_IID)

#endif // IPLAYLISTLIBRARY_H
