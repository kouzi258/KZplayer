#ifndef PLAYLISTSTORE_H
#define PLAYLISTSTORE_H

#include "interface/IPlaylistLibrary.h"

#include <QSqlDatabase>

class PlaylistStore : public IPlaylistLibrary
{
public:
    explicit PlaylistStore(const QString& connectionName = QStringLiteral("QtMusicPlaylistModuleConnection"));
    ~PlaylistStore();

    bool open(const QString& dbPath);
    bool initSchema();

    QString lastError() const override;

    QList<PlaylistInfo> allPlaylists() const override;
    QList<PlaylistSong> songsOfPlaylist(int playlistId) const override;

    bool createPlaylist(const QString& name, const QString& description = QString(), const QString& coverPath = QString()) override;
    bool renamePlaylist(int playlistId, const QString& newName) override;
    bool updatePlaylistDescription(int playlistId, const QString& description) override;
    bool updatePlaylistCover(int playlistId, const QString& coverPath) override;
    bool deletePlaylist(int playlistId) override;

    bool addSongToPlaylist(int playlistId, const PlaylistSong& song) override;
    bool removeSongFromPlaylist(int playlistId, const QString& musicId) override;

private:
    bool ensureWritable() const;
    int nextSongPosition(int playlistId) const;

private:
    QString m_connectionName;
    mutable QString m_lastError;
    QSqlDatabase m_db;
};

#endif // PLAYLISTSTORE_H
