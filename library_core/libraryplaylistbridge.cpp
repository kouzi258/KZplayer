#include "libraryplaylistbridge.h"

#include "librarycore.h"
#include "libraryuserdatacoordinator.h"

LibraryPlaylistBridge::LibraryPlaylistBridge(LibraryCore* libraryCore, QObject* parent)
    : LibraryPlaylistBridge(libraryCore, nullptr, parent)
{
}

LibraryPlaylistBridge::LibraryPlaylistBridge(
    LibraryCore* libraryCore,
    LibraryUserDataCoordinator* coordinator,
    QObject* parent)
    : QObject(parent)
    , m_libraryCore(libraryCore)
    , m_coordinator(coordinator)
{
}

QString LibraryPlaylistBridge::lastError() const
{
    return m_lastError;
}

QList<PlaylistInfo> LibraryPlaylistBridge::allPlaylists() const
{
    QList<PlaylistInfo> result;
    m_lastError.clear();
    if (!m_libraryCore)
    {
        m_lastError = QStringLiteral("LibraryCore 不可用");
        return result;
    }
    const QList<LibraryPlaylist> playlists = m_libraryCore->playlists(&m_lastError);
    for (const LibraryPlaylist& playlist : playlists)
    {
        bool ok = false;
        const int numericId = playlist.playlistId.toInt(&ok);
        if (!ok || numericId <= 0)
        {
            continue;
        }
        result.append(PlaylistInfo{
            numericId, playlist.name, playlist.description, playlist.coverPath,
            playlist.createdAt, playlist.updatedAt});
    }
    return result;
}

QList<PlaylistSong> LibraryPlaylistBridge::songsOfPlaylist(int playlistId) const
{
    QList<PlaylistSong> result;
    m_lastError.clear();
    if (!m_libraryCore)
    {
        m_lastError = QStringLiteral("LibraryCore 不可用");
        return result;
    }
    const QList<LibraryPlaylistItem> items = m_libraryCore->playlistItems(id(playlistId), &m_lastError);
    for (const LibraryPlaylistItem& item : items)
    {
        PlaylistSong song;
        song.musicId = item.assetId;
        song.libraryEntryId = item.entryId;
        song.title = item.title;
        song.artist = item.artist;
        song.album = item.album;
        song.sourceUrl = item.sourceUrl;
        song.coverUrl = item.coverUrl;
        song.lyricUrl = item.lyricUrl;
        song.downloadUrl = item.downloadUrl;
        song.quality = item.quality;
        song.requestContextId = item.requestContextId;
        song.durationMs = item.durationMs;
        song.position = item.position;
        song.addedAt = item.addedAt;
        result.append(song);
    }
    return result;
}

bool LibraryPlaylistBridge::createPlaylist(const QString& name,
                                           const QString& description,
                                           const QString& coverPath)
{
    QString playlistId;
    m_lastError.clear();
    return m_coordinator
        ? m_coordinator->createPlaylist(
            name, description, coverPath, &playlistId, &m_lastError)
        : m_libraryCore && m_libraryCore->createPlaylist(
            name, description, coverPath, &playlistId, &m_lastError);
}

bool LibraryPlaylistBridge::renamePlaylist(int playlistId, const QString& newName)
{
    m_lastError.clear();
    if (!m_coordinator)
        return m_libraryCore && m_libraryCore->renamePlaylist(id(playlistId), newName, &m_lastError);
    LibraryPlaylist value = playlist(playlistId);
    value.name = newName;
    return !value.playlistId.isEmpty() && m_coordinator->createOrUpdatePlaylist(value, &m_lastError);
}

bool LibraryPlaylistBridge::updatePlaylistDescription(int playlistId, const QString& description)
{
    m_lastError.clear();
    if (!m_coordinator)
        return m_libraryCore && m_libraryCore->updatePlaylistDescription(id(playlistId), description, &m_lastError);
    LibraryPlaylist value = playlist(playlistId);
    value.description = description;
    return !value.playlistId.isEmpty() && m_coordinator->createOrUpdatePlaylist(value, &m_lastError);
}

bool LibraryPlaylistBridge::updatePlaylistCover(int playlistId, const QString& coverPath)
{
    m_lastError.clear();
    if (!m_coordinator)
        return m_libraryCore && m_libraryCore->updatePlaylistCover(id(playlistId), coverPath, &m_lastError);
    LibraryPlaylist value = playlist(playlistId);
    value.coverPath = coverPath;
    return !value.playlistId.isEmpty() && m_coordinator->createOrUpdatePlaylist(value, &m_lastError);
}

bool LibraryPlaylistBridge::deletePlaylist(int playlistId)
{
    m_lastError.clear();
    return m_coordinator
        ? m_coordinator->deletePlaylist(id(playlistId), &m_lastError)
        : m_libraryCore && m_libraryCore->deletePlaylist(id(playlistId), &m_lastError);
}

bool LibraryPlaylistBridge::addSongToPlaylist(int playlistId, const PlaylistSong& song)
{
    m_lastError.clear();
    LibraryPlaylistItem item;
    item.assetId = song.musicId;
    item.entryId = song.libraryEntryId;
    item.title = song.title;
    item.artist = song.artist;
    item.album = song.album;
    item.sourceUrl = song.sourceUrl;
    return m_coordinator
        ? m_coordinator->addPlaylistItem(id(playlistId), item, &m_lastError)
        : m_libraryCore && m_libraryCore->addPlaylistItem(id(playlistId), item, &m_lastError);
}

bool LibraryPlaylistBridge::removeSongFromPlaylist(int playlistId, const QString& musicId)
{
    m_lastError.clear();
    return m_coordinator
        ? m_coordinator->removePlaylistItem(id(playlistId), musicId, &m_lastError)
        : m_libraryCore && m_libraryCore->removePlaylistItem(id(playlistId), musicId, &m_lastError);
}

QString LibraryPlaylistBridge::id(int playlistId) const
{
    return playlistId > 0 ? QString::number(playlistId) : QString();
}

LibraryPlaylist LibraryPlaylistBridge::playlist(int playlistId) const
{
    if (!m_libraryCore) return {};
    for (const LibraryPlaylist& value : m_libraryCore->playlists(&m_lastError))
    {
        if (value.playlistId == id(playlistId)) return value;
    }
    m_lastError = QStringLiteral("歌单不存在");
    return {};
}
