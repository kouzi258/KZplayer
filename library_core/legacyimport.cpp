#include "librarydatabase_p.h"
#include "localfilescan_p.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace LibraryDb
{
namespace
{
using LocalFileScan::EntryInput;
using LocalFileScan::normalizedPath;
using LocalFileScan::relativePathForRoot;
using LocalFileScan::sampledFingerprint;

bool pathIsInside(const QString& filePath, const QString& rootPath)
{
    const QString file = comparisonPath(filePath);
    QString root = comparisonPath(rootPath);
    if (!root.endsWith(QLatin1Char('/')))
    {
        root.append(QLatin1Char('/'));
    }
    return file.startsWith(root);
}

// The old databases are optional. Only checkpoint an import after a matching
// schema was read, in the same destination transaction as its rows.
template <class Import>
bool importSources(QSqlDatabase& db, const QStringList& paths, const QStringList& tables,
                   const QString& migrationId, const QString& details,
                   QString* errorMessage, Import importFile)
{
    if (paths.isEmpty())
        return true;
    QSqlQuery completed(db);
    completed.prepare(QStringLiteral("SELECT 1 FROM migration_journal WHERE migration_id=?"));
    completed.addBindValue(migrationId);
    if (!completed.exec())
    {
        *errorMessage = completed.lastError().text();
        return false;
    }
    if (completed.next())
        return true;

    bool imported = false;
    QSet<QString> seen;
    for (const auto& candidate : paths)
    {
        const auto path = normalizedPath(candidate);
        const auto identity = comparisonPath(path);
        if (seen.contains(identity) || !QFileInfo(path).isFile())
            continue;
        seen.insert(identity);

        auto connection = openDatabase(path, true, errorMessage);
        if (!connection)
        {
            *errorMessage = QStringLiteral("无法只读打开 %1 · %2").arg(path, *errorMessage);
            return false;
        }
        auto& legacy = connection->database();
        QSqlQuery schema(legacy);
        if (!schema.exec(QStringLiteral("SELECT name FROM sqlite_master WHERE type='table'")))
        {
            *errorMessage = schema.lastError().text();
            return false;
        }
        QSet<QString> missing(tables.cbegin(), tables.cend());
        while (schema.next())
            missing.remove(schema.value(0).toString().toLower());
        if (schema.lastError().isValid())
        {
            *errorMessage = schema.lastError().text();
            return false;
        }
        if (!missing.isEmpty())
            continue;
        if (!importFile(legacy, path))
            return false;
        imported = true;
    }
    if (!imported)
        return true;

    QSqlQuery journal(db);
    journal.prepare(QStringLiteral(
        "INSERT INTO migration_journal(migration_id, completed_at, details) VALUES(?, ?, ?)"));
    journal.addBindValue(migrationId);
    journal.addBindValue(nowUtc());
    journal.addBindValue(details);
    if (journal.exec())
        return true;
    *errorMessage = journal.lastError().text();
    return false;
}

LibraryRootSpec rootForLegacyPath(
    QSqlDatabase& database,
    const QString& filePath,
    const QList<LibraryRootSpec>& configuredRoots,
    QString* errorMessage)
{
    for (LibraryRootSpec root : configuredRoots)
    {
        root.path = normalizedPath(root.path);
        if (pathIsInside(filePath, root.path))
        {
            if (root.rootId.isEmpty())
            {
                root.rootId = deterministicId(
                    QStringLiteral("root_"), comparisonPath(root.path).toUtf8());
            }
            return root;
        }
    }

    LibraryRootSpec root;
    root.path = QFileInfo(filePath).absolutePath();
    root.kind = LibraryRootKind::Reference;
    root.recursive = false;
    root.rootId = deterministicId(
        QStringLiteral("root_"), comparisonPath(root.path).toUtf8());
    if (!ensureRoot(database, root, errorMessage))
    {
        return {};
    }
    return root;
}

bool insertFavorite(QSqlDatabase& database, const QString& assetId, QString* errorMessage)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO favorites(asset_id, created_at) VALUES(?, ?) "
        "ON CONFLICT(asset_id) DO NOTHING"));
    query.addBindValue(assetId);
    query.addBindValue(nowUtc());
    if (!query.exec())
    {
        *errorMessage = query.lastError().text();
        return false;
    }
    return true;
}

bool insertHistory(
    QSqlDatabase& database,
    const QString& assetId,
    const QString& entryId,
    const EntryInput& input,
    QString* errorMessage)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO playback_history(asset_id, entry_id, played_at, snapshot_title, "
        "snapshot_artist, snapshot_album, snapshot_source_url, snapshot_cover_url, "
        "snapshot_lyric_url, duration_ms) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(assetId);
    query.addBindValue(entryId.isEmpty() ? QVariant() : QVariant(entryId));
    query.addBindValue(nowUtc());
    query.addBindValue(input.title);
    query.addBindValue(input.artist);
    query.addBindValue(input.album);
    query.addBindValue(input.sourceUrl);
    query.addBindValue(input.coverUrl);
    query.addBindValue(input.lyricUrl);
    query.addBindValue(input.durationMs);
    if (!query.exec())
    {
        *errorMessage = query.lastError().text();
        return false;
    }
    return true;
}

bool importMusic(QSqlDatabase& libraryDatabase, QSqlDatabase& legacy,
                 const QString& sourcePath, const LibraryOpenOptions& options, QString* errorMessage)
{
    QSqlQuery rows(legacy);
    if (!rows.exec(QStringLiteral(
            "SELECT musicId, musicName, musicSinger, albumName, musicUrl, duration, "
            "isLike, isHistory FROM MusicInfo")))
    {
        *errorMessage = rows.lastError().text();
        return false;
    }

    while (rows.next())
    {
        EntryInput input;
        input.legacyId = rows.value(0).toString();
        input.title = rows.value(1).toString();
        input.artist = rows.value(2).toString();
        input.album = rows.value(3).toString();
        input.sourceUrl = rows.value(4).toString();
        input.durationMs = rows.value(5).toLongLong();
        const bool liked = rows.value(6).toBool();
        const bool history = rows.value(7).toBool()
            || input.legacyId.startsWith(QStringLiteral("history_"));

        QUrl url(input.sourceUrl);
        if (QDir::isAbsolutePath(input.sourceUrl)
            || !url.isValid()
            || url.scheme().isEmpty())
        {
            url = QUrl::fromLocalFile(input.sourceUrl);
        }
        if (!url.isLocalFile())
        {
            continue;
        }
        input.sourceUrl = url.toString(QUrl::FullyEncoded);
        const QString localPath = url.toLocalFile();
        const QFileInfo fileInfo(localPath);
        input.available = fileInfo.isFile();
        input.fileSize = input.available ? fileInfo.size() : 0;
        input.modifiedMs = input.available
            ? fileInfo.lastModified().toMSecsSinceEpoch() : 0;
        if (input.available)
        {
            QString fingerprintError;
            input.fingerprint = sampledFingerprint(localPath, &fingerprintError);
            if (input.fingerprint.isEmpty())
            {
                *errorMessage = QStringLiteral("无法计算旧曲库文件指纹 %1: %2")
                    .arg(localPath, fingerprintError);
                return false;
            }
        }
        else
        {
            input.fingerprint = deterministicId(
                QStringLiteral("legacy_"),
                (input.legacyId + QLatin1Char('|') + input.sourceUrl).toUtf8());
        }

        LibraryRootSpec root = rootForLegacyPath(
            libraryDatabase,
            localPath.isEmpty() ? sourcePath : localPath,
            options.roots,
            errorMessage);
        if (root.rootId.isEmpty())
        {
            return false;
        }
        input.rootId = root.rootId;
        input.relativePath = localPath.isEmpty()
            ? QFileInfo(url.path()).fileName()
            : relativePathForRoot(localPath, root.path);

        EntryIdentity saved;
        if (!upsertEntry(libraryDatabase, input, nullptr, &saved, errorMessage))
        {
            return false;
        }
        if (liked && !insertFavorite(libraryDatabase, saved.assetId, errorMessage))
        {
            return false;
        }
        if (history && !insertHistory(
                libraryDatabase, saved.assetId, saved.entryId, input, errorMessage))
        {
            return false;
        }
    }
    if (!rows.lastError().isValid())
        return true;
    *errorMessage = rows.lastError().text();
    return false;
}

bool importPlaylists(QSqlDatabase& libraryDatabase, QSqlDatabase& legacy,
                     const QString& sourceIdentity, QString* errorMessage)
{
    QHash<int, QString> playlistIds;
    QSqlQuery playlists(legacy);
    // The old writable PlaylistStore added cover_path on open. A read-only
    // migration must also accept files from before that upgrade.
    const bool covers = columnExists(legacy, QStringLiteral("playlists"),
                                     QStringLiteral("cover_path"));
    if (!playlists.exec(QStringLiteral(
            "SELECT id,name,description,%1,created_at,updated_at FROM playlists")
            .arg(covers ? QStringLiteral("cover_path") : QStringLiteral("NULL"))))
    {
        *errorMessage = playlists.lastError().text();
        return false;
    }
    while (playlists.next())
    {
        const int legacyId = playlists.value(0).toInt();
        QString playlistId = QString::number(legacyId);
        QSqlQuery collision(libraryDatabase);
        collision.prepare(QStringLiteral("SELECT 1 FROM playlists WHERE playlist_id=?"));
        collision.addBindValue(playlistId);
        if (collision.exec() && collision.next())
        {
            playlistId = QString::number(
                (QCryptographicHash::hash(
                     (sourceIdentity + QLatin1Char('|') + playlistId).toUtf8(),
                     QCryptographicHash::Sha256).left(4).toHex().toUInt(nullptr, 16)
                 % 2000000000U) + 1U);
        }
        QSqlQuery insert(libraryDatabase);
        insert.prepare(QStringLiteral(
            "INSERT OR IGNORE INTO playlists(playlist_id,name,description,cover_path,created_at,updated_at) "
            "VALUES(?,?,?,?,?,?)"));
        insert.addBindValue(playlistId);
        insert.addBindValue(playlists.value(1));
        insert.addBindValue(playlists.value(2));
        insert.addBindValue(playlists.value(3));
        insert.addBindValue(playlists.value(4).toString().isEmpty() ? nowUtc() : playlists.value(4));
        insert.addBindValue(playlists.value(5).toString().isEmpty() ? nowUtc() : playlists.value(5));
        if (!insert.exec())
        {
            *errorMessage = insert.lastError().text();
            return false;
        }
        playlistIds.insert(legacyId, playlistId);
    }

    if (playlists.lastError().isValid())
    {
        *errorMessage = playlists.lastError().text();
        return false;
    }

    QSqlQuery songs(legacy);
    if (!songs.exec(QStringLiteral(
            "SELECT playlist_id,music_id,title,artist,album,source_url,position,added_at "
            "FROM playlist_songs ORDER BY playlist_id,position,id")))
    {
        *errorMessage = songs.lastError().text();
        return false;
    }
    while (songs.next())
    {
        const QString playlistId = playlistIds.value(songs.value(0).toInt());
        if (playlistId.isEmpty())
        {
            continue;
        }
        const QString legacyMusicId = songs.value(1).toString();
        QUrl sourceUrl(songs.value(5).toString());
        if (QDir::isAbsolutePath(songs.value(5).toString()) || sourceUrl.scheme().isEmpty())
        {
            sourceUrl = QUrl::fromLocalFile(songs.value(5).toString());
        }
        const QString encodedSource = sourceUrl.toString(QUrl::FullyEncoded);
        LibraryPlaylistItem target;
        target.assetId = legacyMusicId;
        target.sourceUrl = encodedSource;
        EntryIdentity saved;
        if (!resolvePlaylistEntry(libraryDatabase, target, PlaylistLookup::AllowUrlFallback, &saved, errorMessage))
            return false;
        auto& [assetId, entryId] = saved;
        if (assetId.isEmpty())
        {
            const QString fingerprint = deterministicId(
                QStringLiteral("legacy_playlist_"),
                (legacyMusicId + QLatin1Char('|') + encodedSource).toUtf8());
            assetId = deterministicId(QStringLiteral("asset_"), fingerprint.toUtf8());
            entryId = deterministicId(QStringLiteral("entry_"),
                                      (assetId + QLatin1Char('|') + encodedSource).toUtf8());
            const QString timestamp = nowUtc();
            QSqlQuery asset(libraryDatabase);
            asset.prepare(QStringLiteral(
                "INSERT OR IGNORE INTO media_assets(asset_id,content_fingerprint,legacy_id,title,artist,album,"
                "version_tag,created_at,updated_at) VALUES(?,?,?,?,?,?,?,?,?)"));
            asset.addBindValue(assetId);
            asset.addBindValue(fingerprint);
            asset.addBindValue(legacyMusicId);
            asset.addBindValue(songs.value(2));
            asset.addBindValue(songs.value(3));
            asset.addBindValue(songs.value(4));
            asset.addBindValue(fingerprint);
            asset.addBindValue(timestamp);
            asset.addBindValue(timestamp);
            if (!asset.exec())
            {
                *errorMessage = asset.lastError().text();
                return false;
            }
            QSqlQuery entry(libraryDatabase);
            entry.prepare(QStringLiteral(
                "INSERT OR IGNORE INTO library_entries(entry_id,asset_id,source_url,source_kind,state,"
                "observed_fingerprint,created_at,updated_at) VALUES(?,?,?,?,?,?,?,?)"));
            entry.addBindValue(entryId);
            entry.addBindValue(assetId);
            entry.addBindValue(encodedSource);
            entry.addBindValue(sourceUrl.isLocalFile() ? QStringLiteral("local") : QStringLiteral("remote"));
            entry.addBindValue(sourceUrl.isLocalFile() && !QFileInfo(sourceUrl.toLocalFile()).isFile()
                                   ? QStringLiteral("offline") : QStringLiteral("available"));
            entry.addBindValue(fingerprint);
            entry.addBindValue(timestamp);
            entry.addBindValue(timestamp);
            if (!entry.exec())
            {
                *errorMessage = entry.lastError().text();
                return false;
            }
        }

        QSqlQuery positionQuery(libraryDatabase);
        positionQuery.prepare(QStringLiteral(
            "SELECT COALESCE(MAX(position),0)+1 FROM playlist_items WHERE playlist_id=?"));
        positionQuery.addBindValue(playlistId);
        int nextPosition = 1;
        if (positionQuery.exec() && positionQuery.next())
        {
            nextPosition = qMax(1, positionQuery.value(0).toInt());
        }
        const int position = qMax(nextPosition, songs.value(6).toInt());
        QSqlQuery item(libraryDatabase);
        item.prepare(QStringLiteral(
            "INSERT OR IGNORE INTO playlist_items(item_id,playlist_id,entry_id,asset_id,position,"
            "snapshot_title,snapshot_artist,snapshot_album,snapshot_source_url,added_at) "
            "VALUES(?,?,?,?,?,?,?,?,?,?)"));
        item.addBindValue(deterministicId(
            QStringLiteral("playlist_item_"),
            (sourceIdentity + QLatin1Char('|') + playlistId + QLatin1Char('|')
             + legacyMusicId + QLatin1Char('|') + QString::number(position)).toUtf8()));
        item.addBindValue(playlistId);
        item.addBindValue(entryId.isEmpty() ? QVariant() : QVariant(entryId));
        item.addBindValue(assetId);
        item.addBindValue(position);
        item.addBindValue(songs.value(2));
        item.addBindValue(songs.value(3));
        item.addBindValue(songs.value(4));
        item.addBindValue(encodedSource);
        item.addBindValue(songs.value(7).toString().isEmpty() ? nowUtc() : songs.value(7));
        if (!item.exec())
        {
            *errorMessage = item.lastError().text();
            return false;
        }
    }
    if (!songs.lastError().isValid())
        return true;
    *errorMessage = songs.lastError().text();
    return false;
}
}

bool migrateLegacyMusicInfo(QSqlDatabase& db, const LibraryOpenOptions& options, QString* errorMessage)
{
    return importSources(db, options.legacyDatabasePaths, {QStringLiteral("musicinfo")},
                         QStringLiteral("legacy_music_info_v1"),
                         QStringLiteral("MusicInfo imported read-only"), errorMessage,
                         [&](QSqlDatabase& legacy, const QString& path) {
                             return importMusic(db, legacy, path, options, errorMessage);
                         });
}

bool migrateLegacyPlaylists(QSqlDatabase& db, const LibraryOpenOptions& options, QString* errorMessage)
{
    return importSources(db, options.legacyPlaylistDatabasePaths,
                         {QStringLiteral("playlists"), QStringLiteral("playlist_songs")},
                         QStringLiteral("legacy_playlist_store_v1"),
                         QStringLiteral("playlist_module.db imported read-only"), errorMessage,
                         [&](QSqlDatabase& legacy, const QString& path) {
                             return importPlaylists(db, legacy, comparisonPath(path), errorMessage);
                         });
}
}
