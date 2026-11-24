#include "playlistpluginmessages.h"

#include <QUrl>
#include <QVariantList>

namespace
{
namespace Keys
{
inline const QString MusicId = QStringLiteral("musicId");
inline const QString Title = QStringLiteral("title");
inline const QString Artist = QStringLiteral("artist");
inline const QString Album = QStringLiteral("album");
inline const QString Url = QStringLiteral("url");
inline const QString SourceUrl = QStringLiteral("sourceUrl");
inline const QString CoverUrl = QStringLiteral("coverUrl");
inline const QString LyricUrl = QStringLiteral("lyricUrl");
inline const QString DownloadUrl = QStringLiteral("downloadUrl");
inline const QString Quality = QStringLiteral("quality");
inline const QString Paths = QStringLiteral("paths");
inline const QString PlaylistId = QStringLiteral("playlistId");
inline const QString Songs = QStringLiteral("songs");
inline const QString Index = QStringLiteral("index");
inline const QString Position = QStringLiteral("position");
inline const QString AddedAt = QStringLiteral("addedAt");
inline const QString LibraryEntryId = QStringLiteral("libraryEntryId");
inline const QString RequestContextId = QStringLiteral("requestContextId");
inline const QString DurationMs = QStringLiteral("durationMs");
}
}

QVariantMap PlaylistPluginMessages::selectMusicPayload(const Music& music)
{
    QVariantMap payload;
    payload.insert(Keys::MusicId, music.getMusicId());
    payload.insert(Keys::Title, music.getMusicName());
    payload.insert(Keys::Artist, music.getMusicSinger());
    payload.insert(Keys::Album, music.getMusicAlbum());
    payload.insert(Keys::Url, music.getMusicUrl().toString());
    payload.insert(Keys::CoverUrl, music.getCoverUrl());
    payload.insert(Keys::LyricUrl, music.getLyricUrl());
    payload.insert(Keys::DownloadUrl, music.getDownloadUrl());
    payload.insert(Keys::Quality, music.getQuality());
    return payload;
}

Music PlaylistPluginMessages::musicFromSelectPayload(const QVariantMap& payload)
{
    Music music;
    music.setMusicId(payload.value(Keys::MusicId).toString());
    music.setMusicName(payload.value(Keys::Title).toString());
    music.setMusicSinger(payload.value(Keys::Artist).toString());
    music.setMusicAlbum(payload.value(Keys::Album).toString());
    music.setMusicUrl(QUrl(payload.value(Keys::Url).toString()));
    music.setCoverUrl(payload.value(Keys::CoverUrl).toString());
    music.setLyricUrl(payload.value(Keys::LyricUrl).toString());
    music.setDownloadUrl(payload.value(Keys::DownloadUrl).toString());
    music.setQuality(payload.value(Keys::Quality).toString());
    return music;
}

QVariantMap PlaylistPluginMessages::importFilesRequestedPayload(const QStringList& paths, int playlistId)
{
    QVariantMap payload;
    payload.insert(Keys::Paths, paths);
    payload.insert(Keys::PlaylistId, playlistId);
    return payload;
}

QVariantMap PlaylistPluginMessages::importedFilesPayload(const QStringList& paths, int playlistId)
{
    return importFilesRequestedPayload(paths, playlistId);
}

QStringList PlaylistPluginMessages::pathsFromImportPayload(const QVariantMap& payload)
{
    return payload.value(Keys::Paths).toStringList();
}

int PlaylistPluginMessages::playlistIdFromPayload(const QVariantMap& payload)
{
    return payload.value(Keys::PlaylistId).toInt();
}

QVariantMap PlaylistPluginMessages::playRequestedPayload(const QList<PlaylistSong>& songs, int index)
{
    QVariantList songList;
    for (const PlaylistSong& song : songs)
    {
        songList.append(songPayload(song));
    }

    QVariantMap payload;
    payload.insert(Keys::Songs, songList);
    payload.insert(Keys::Index, index);
    return payload;
}

QList<PlaylistSong> PlaylistPluginMessages::songsFromPlayPayload(const QVariantMap& payload)
{
    QList<PlaylistSong> songs;
    const QVariantList songList = payload.value(Keys::Songs).toList();
    for (const QVariant& item : songList)
    {
        songs.append(songFromPayload(item.toMap()));
    }
    return songs;
}

int PlaylistPluginMessages::playIndexFromPayload(const QVariantMap& payload)
{
    return payload.value(Keys::Index).toInt();
}

QVariantMap PlaylistPluginMessages::songPayload(const PlaylistSong& song)
{
    QVariantMap payload;
    payload.insert(Keys::MusicId, song.musicId);
    payload.insert(Keys::LibraryEntryId, song.libraryEntryId);
    payload.insert(Keys::Title, song.title);
    payload.insert(Keys::Artist, song.artist);
    payload.insert(Keys::Album, song.album);
    payload.insert(Keys::SourceUrl, song.sourceUrl);
    payload.insert(Keys::CoverUrl, song.coverUrl);
    payload.insert(Keys::LyricUrl, song.lyricUrl);
    payload.insert(Keys::DownloadUrl, song.downloadUrl);
    payload.insert(Keys::Quality, song.quality);
    payload.insert(Keys::RequestContextId, song.requestContextId);
    payload.insert(Keys::DurationMs, song.durationMs);
    payload.insert(Keys::Position, song.position);
    payload.insert(Keys::AddedAt, song.addedAt);
    return payload;
}

PlaylistSong PlaylistPluginMessages::songFromPayload(const QVariantMap& payload)
{
    PlaylistSong song;
    song.musicId = payload.value(Keys::MusicId).toString();
    song.libraryEntryId = payload.value(Keys::LibraryEntryId).toString();
    song.title = payload.value(Keys::Title).toString();
    song.artist = payload.value(Keys::Artist).toString();
    song.album = payload.value(Keys::Album).toString();
    song.sourceUrl = payload.value(Keys::SourceUrl).toString();
    song.coverUrl = payload.value(Keys::CoverUrl).toString();
    song.lyricUrl = payload.value(Keys::LyricUrl).toString();
    song.downloadUrl = payload.value(Keys::DownloadUrl).toString();
    song.quality = payload.value(Keys::Quality).toString();
    song.requestContextId = payload.value(Keys::RequestContextId).toString();
    song.durationMs = payload.value(Keys::DurationMs).toLongLong();
    song.position = payload.value(Keys::Position).toInt();
    song.addedAt = payload.value(Keys::AddedAt).toString();
    return song;
}
