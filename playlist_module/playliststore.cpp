#include "playliststore.h"
#include "user_data/userdataruntimecontext.h"

#include <QDateTime>
#include <QSqlError>
#include <QSqlQuery>
#include <QSet>
#include <QVariant>

PlaylistStore::PlaylistStore(const QString& connectionName)
    : m_connectionName(connectionName)
{
}

PlaylistStore::~PlaylistStore()
{
    if (m_db.isValid() && m_db.isOpen())
    {
        m_db.close();
    }
}

bool PlaylistStore::open(const QString& dbPath)
{
    if (QSqlDatabase::contains(m_connectionName))
    {
        m_db = QSqlDatabase::database(m_connectionName);
    }
    else
    {
        m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    }

    if (!UserDataRuntimeContext::canWrite())
    {
        m_db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    }
    m_db.setDatabaseName(dbPath);
    if (!m_db.open())
    {
        m_lastError = m_db.lastError().text();
        return false;
    }

    return UserDataRuntimeContext::canWrite() ? initSchema() : true;
}

bool PlaylistStore::initSchema()
{
    if (!ensureWritable())
    {
        return false;
    }
    if (!m_db.isOpen())
    {
        m_lastError = QStringLiteral("数据库未打开");
        return false;
    }

    QSqlQuery query(m_db);
    const QString createPlaylists = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS playlists ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "name TEXT NOT NULL UNIQUE,"
        "description TEXT,"
        "cover_path TEXT,"
        "created_at TEXT NOT NULL,"
        "updated_at TEXT NOT NULL"
        ")");

    if (!query.exec(createPlaylists))
    {
        m_lastError = query.lastError().text();
        return false;
    }

    QSet<QString> playlistColumns;
    QSqlQuery columnQuery(m_db);
    if (columnQuery.exec(QStringLiteral("PRAGMA table_info(playlists)")))
    {
        while (columnQuery.next())
        {
            playlistColumns.insert(columnQuery.value(1).toString());
        }
    }
    if (!playlistColumns.contains(QStringLiteral("cover_path")))
    {
        QSqlQuery alterQuery(m_db);
        if (!alterQuery.exec(QStringLiteral("ALTER TABLE playlists ADD COLUMN cover_path TEXT")))
        {
            m_lastError = alterQuery.lastError().text();
            return false;
        }
    }

    const QString createPlaylistSongs = QStringLiteral(
        "CREATE TABLE IF NOT EXISTS playlist_songs ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "playlist_id INTEGER NOT NULL,"
        "music_id TEXT NOT NULL,"
        "title TEXT NOT NULL,"
        "artist TEXT,"
        "album TEXT,"
        "source_url TEXT,"
        "position INTEGER NOT NULL,"
        "added_at TEXT NOT NULL,"
        "UNIQUE(playlist_id, music_id),"
        "FOREIGN KEY(playlist_id) REFERENCES playlists(id) ON DELETE CASCADE"
        ")");

    if (!query.exec(createPlaylistSongs))
    {
        m_lastError = query.lastError().text();
        return false;
    }

    return true;
}

QString PlaylistStore::lastError() const
{
    return m_lastError;
}

QList<PlaylistInfo> PlaylistStore::allPlaylists() const
{
    QList<PlaylistInfo> result;
    if (!m_db.isOpen())
    {
        return result;
    }

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "SELECT id, name, description, cover_path, created_at, updated_at "
        "FROM playlists ORDER BY updated_at DESC, id DESC"));

    if (!query.exec())
    {
        m_lastError = query.lastError().text();
        return result;
    }

    while (query.next())
    {
        PlaylistInfo info;
        info.id = query.value(0).toInt();
        info.name = query.value(1).toString();
        info.description = query.value(2).toString();
        info.coverPath = query.value(3).toString();
        info.createdAt = query.value(4).toString();
        info.updatedAt = query.value(5).toString();
        result.append(info);
    }

    return result;
}

QList<PlaylistSong> PlaylistStore::songsOfPlaylist(int playlistId) const
{
    QList<PlaylistSong> result;
    if (!m_db.isOpen() || playlistId <= 0)
    {
        return result;
    }

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "SELECT music_id, title, artist, album, source_url, position, added_at "
        "FROM playlist_songs WHERE playlist_id = ? ORDER BY position ASC, id ASC"));
    query.addBindValue(playlistId);

    if (!query.exec())
    {
        m_lastError = query.lastError().text();
        return result;
    }

    while (query.next())
    {
        PlaylistSong song;
        song.musicId = query.value(0).toString();
        song.title = query.value(1).toString();
        song.artist = query.value(2).toString();
        song.album = query.value(3).toString();
        song.sourceUrl = query.value(4).toString();
        song.position = query.value(5).toInt();
        song.addedAt = query.value(6).toString();
        result.append(song);
    }

    return result;
}

bool PlaylistStore::createPlaylist(const QString& name, const QString& description, const QString& coverPath)
{
    if (!ensureWritable())
    {
        return false;
    }
    if (!m_db.isOpen())
    {
        m_lastError = QStringLiteral("数据库未打开");
        return false;
    }

    const QString trimmedName = name.trimmed();
    if (trimmedName.isEmpty())
    {
        m_lastError = QStringLiteral("歌单名称不能为空");
        return false;
    }

    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT INTO playlists (name, description, cover_path, created_at, updated_at) VALUES (?, ?, ?, ?, ?)"));
    query.addBindValue(trimmedName);
    query.addBindValue(description.trimmed());
    query.addBindValue(coverPath.trimmed());
    query.addBindValue(now);
    query.addBindValue(now);

    if (!query.exec())
    {
        m_lastError = query.lastError().text();
        return false;
    }

    return true;
}

bool PlaylistStore::renamePlaylist(int playlistId, const QString& newName)
{
    if (!ensureWritable())
    {
        return false;
    }
    if (!m_db.isOpen())
    {
        m_lastError = QStringLiteral("数据库未打开");
        return false;
    }

    const QString trimmedName = newName.trimmed();
    if (playlistId <= 0 || trimmedName.isEmpty())
    {
        m_lastError = QStringLiteral("歌单参数无效");
        return false;
    }

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE playlists SET name = ?, updated_at = ? WHERE id = ?"));
    query.addBindValue(trimmedName);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    query.addBindValue(playlistId);

    if (!query.exec())
    {
        m_lastError = query.lastError().text();
        return false;
    }

    return query.numRowsAffected() > 0;
}

bool PlaylistStore::updatePlaylistDescription(int playlistId, const QString& description)
{
    if (!ensureWritable())
    {
        return false;
    }
    if (!m_db.isOpen())
    {
        m_lastError = QStringLiteral("数据库未打开");
        return false;
    }

    if (playlistId <= 0)
    {
        m_lastError = QStringLiteral("歌单参数无效");
        return false;
    }

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE playlists SET description = ?, updated_at = ? WHERE id = ?"));
    query.addBindValue(description.trimmed());
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    query.addBindValue(playlistId);

    if (!query.exec())
    {
        m_lastError = query.lastError().text();
        return false;
    }

    return query.numRowsAffected() > 0;
}

bool PlaylistStore::updatePlaylistCover(int playlistId, const QString& coverPath)
{
    if (!ensureWritable())
    {
        return false;
    }
    if (!m_db.isOpen())
    {
        m_lastError = QStringLiteral("数据库未打开");
        return false;
    }

    if (playlistId <= 0)
    {
        m_lastError = QStringLiteral("歌单参数无效");
        return false;
    }

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("UPDATE playlists SET cover_path = ?, updated_at = ? WHERE id = ?"));
    query.addBindValue(coverPath.trimmed());
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    query.addBindValue(playlistId);

    if (!query.exec())
    {
        m_lastError = query.lastError().text();
        return false;
    }

    return query.numRowsAffected() > 0;
}

bool PlaylistStore::deletePlaylist(int playlistId)
{
    if (!ensureWritable())
    {
        return false;
    }
    if (!m_db.isOpen())
    {
        m_lastError = QStringLiteral("数据库未打开");
        return false;
    }

    if (playlistId <= 0)
    {
        m_lastError = QStringLiteral("歌单参数无效");
        return false;
    }

    QSqlQuery tx(m_db);
    tx.exec(QStringLiteral("BEGIN"));

    QSqlQuery delSongs(m_db);
    delSongs.prepare(QStringLiteral("DELETE FROM playlist_songs WHERE playlist_id = ?"));
    delSongs.addBindValue(playlistId);
    if (!delSongs.exec())
    {
        m_lastError = delSongs.lastError().text();
        tx.exec(QStringLiteral("ROLLBACK"));
        return false;
    }

    QSqlQuery delPlaylist(m_db);
    delPlaylist.prepare(QStringLiteral("DELETE FROM playlists WHERE id = ?"));
    delPlaylist.addBindValue(playlistId);
    if (!delPlaylist.exec())
    {
        m_lastError = delPlaylist.lastError().text();
        tx.exec(QStringLiteral("ROLLBACK"));
        return false;
    }

    tx.exec(QStringLiteral("COMMIT"));
    return true;
}

int PlaylistStore::nextSongPosition(int playlistId) const
{
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT COALESCE(MAX(position), 0) + 1 FROM playlist_songs WHERE playlist_id = ?"));
    query.addBindValue(playlistId);

    if (!query.exec() || !query.next())
    {
        return 1;
    }

    return query.value(0).toInt();
}

bool PlaylistStore::addSongToPlaylist(int playlistId, const PlaylistSong& song)
{
    if (!ensureWritable())
    {
        return false;
    }
    if (!m_db.isOpen())
    {
        m_lastError = QStringLiteral("数据库未打开");
        return false;
    }

    if (playlistId <= 0 || song.musicId.trimmed().isEmpty() || song.title.trimmed().isEmpty())
    {
        m_lastError = QStringLiteral("歌曲参数无效");
        return false;
    }

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT INTO playlist_songs (playlist_id, music_id, title, artist, album, source_url, position, added_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(playlistId);
    query.addBindValue(song.musicId.trimmed());
    query.addBindValue(song.title.trimmed());
    query.addBindValue(song.artist.trimmed());
    query.addBindValue(song.album.trimmed());
    query.addBindValue(song.sourceUrl.trimmed());
    query.addBindValue(nextSongPosition(playlistId));
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));

    if (!query.exec())
    {
        m_lastError = query.lastError().text();
        return false;
    }

    QSqlQuery updatePlaylist(m_db);
    updatePlaylist.prepare(QStringLiteral("UPDATE playlists SET updated_at = ? WHERE id = ?"));
    updatePlaylist.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    updatePlaylist.addBindValue(playlistId);
    updatePlaylist.exec();

    return true;
}

bool PlaylistStore::removeSongFromPlaylist(int playlistId, const QString& musicId)
{
    if (!ensureWritable())
    {
        return false;
    }
    if (!m_db.isOpen())
    {
        m_lastError = QStringLiteral("数据库未打开");
        return false;
    }

    if (playlistId <= 0 || musicId.trimmed().isEmpty())
    {
        m_lastError = QStringLiteral("歌曲参数无效");
        return false;
    }

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM playlist_songs WHERE playlist_id = ? AND music_id = ?"));
    query.addBindValue(playlistId);
    query.addBindValue(musicId.trimmed());

    if (!query.exec())
    {
        m_lastError = query.lastError().text();
        return false;
    }

    QSqlQuery updatePlaylist(m_db);
    updatePlaylist.prepare(QStringLiteral("UPDATE playlists SET updated_at = ? WHERE id = ?"));
    updatePlaylist.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    updatePlaylist.addBindValue(playlistId);
    updatePlaylist.exec();

    return query.numRowsAffected() > 0;
}

bool PlaylistStore::ensureWritable() const
{
    QString writeError;
    if (UserDataRuntimeContext::canWrite(&writeError))
    {
        return true;
    }
    m_lastError = writeError;
    return false;
}
