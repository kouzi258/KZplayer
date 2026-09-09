#ifndef LIBRARYPLAYLISTBRIDGE_H
#define LIBRARYPLAYLISTBRIDGE_H

#include "interface/IPlaylistLibrary.h"

#include <QObject>

class LibraryCore;
class LibraryUserDataCoordinator;
struct LibraryPlaylist;

class LibraryPlaylistBridge final : public QObject, public IPlaylistLibrary
{
    Q_OBJECT
    Q_INTERFACES(IPlaylistLibrary)

public:
    explicit LibraryPlaylistBridge(LibraryCore* libraryCore, QObject* parent = nullptr);
    LibraryPlaylistBridge(
        LibraryCore* libraryCore,
        LibraryUserDataCoordinator* coordinator,
        QObject* parent);

    QString lastError() const override;
    QList<PlaylistInfo> allPlaylists() const override;
    QList<PlaylistSong> songsOfPlaylist(int playlistId) const override;
    bool createPlaylist(const QString& name,
                        const QString& description,
                        const QString& coverPath) override;
    bool renamePlaylist(int playlistId, const QString& newName) override;
    bool updatePlaylistDescription(int playlistId, const QString& description) override;
    bool updatePlaylistCover(int playlistId, const QString& coverPath) override;
    bool deletePlaylist(int playlistId) override;
    bool addSongToPlaylist(int playlistId, const PlaylistSong& song) override;
    bool removeSongFromPlaylist(int playlistId, const QString& musicId) override;

private:
    QString id(int playlistId) const;
    LibraryPlaylist playlist(int playlistId) const;
    LibraryCore* m_libraryCore = nullptr;
    LibraryUserDataCoordinator* m_coordinator = nullptr;
    mutable QString m_lastError;
};

#endif // LIBRARYPLAYLISTBRIDGE_H
