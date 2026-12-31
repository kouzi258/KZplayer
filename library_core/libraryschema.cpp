#include "librarydatabase_p.h"
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace LibraryDb
{
namespace
{
constexpr int kSchemaVersion = 6;

bool addColumnIfMissing(
    QSqlDatabase& database,
    const QString& tableName,
    const QString& columnName,
    const QString& declaration,
    QString* errorMessage)
{
    if (columnExists(database, tableName, columnName))
    {
        return true;
    }
    return execute(
        database,
        QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
            .arg(tableName, columnName, declaration),
        errorMessage);
}

int schemaVersion(QSqlDatabase& database, QString* errorMessage)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT version FROM library_schema WHERE singleton_id=1")))
    {
        *errorMessage = query.lastError().text();
        return 0;
    }
    const int version = query.next() ? query.value(0).toInt() : 0;
    if (version < 1 || version > kSchemaVersion)
    {
        *errorMessage = version < 1 ? QStringLiteral("资料库 schema 版本无效")
                                    : QStringLiteral("资料库 schema 版本高于当前客户端");
        return 0;
    }
    return version;
}
}

bool checkReadOnlySchema(QSqlDatabase& database, QString* errorMessage)
{
    const int version = schemaVersion(database, errorMessage);
    if (version > 0 && version < kSchemaVersion)
        *errorMessage = QStringLiteral("资料库需要升级，无法在只读模式下打开");
    return version == kSchemaVersion;
}

bool createSchema(QSqlDatabase& database, QString* errorMessage)
{
    const QStringList statements = {
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS library_schema ("
            "singleton_id INTEGER PRIMARY KEY CHECK(singleton_id = 1),"
            "version INTEGER NOT NULL, updated_at TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS migration_journal ("
            "migration_id TEXT PRIMARY KEY, completed_at TEXT NOT NULL, details TEXT)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS media_assets ("
            "asset_id TEXT PRIMARY KEY, content_fingerprint TEXT NOT NULL UNIQUE,"
            "full_content_hash TEXT, legacy_id TEXT, title TEXT NOT NULL,"
            "artist TEXT, album TEXT, duration_ms INTEGER NOT NULL DEFAULT 0,"
            "cover_url TEXT, lyric_url TEXT, quality TEXT, version_tag TEXT NOT NULL,"
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS mv_videos ("
            "mv_id TEXT PRIMARY KEY, audio_asset_id TEXT UNIQUE REFERENCES media_assets(asset_id),"
            "title TEXT NOT NULL, local_url TEXT NOT NULL DEFAULT '', web_url TEXT NOT NULL DEFAULT '',"
            "manual_binding INTEGER NOT NULL DEFAULT 0 CHECK(manual_binding IN (0,1)),"
            "updated_at TEXT NOT NULL)"),
        QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS idx_mv_local ON mv_videos(local_url) WHERE local_url<>''"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS library_roots ("
            "root_id TEXT PRIMARY KEY, path TEXT NOT NULL UNIQUE, kind TEXT NOT NULL,"
            "recursive INTEGER NOT NULL DEFAULT 1, state TEXT NOT NULL DEFAULT 'available',"
            "last_scanned_at TEXT, server_id TEXT, catalog_revision INTEGER NOT NULL DEFAULT 0,"
            "protocol_version INTEGER NOT NULL DEFAULT 0,"
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS library_entries ("
            "entry_id TEXT PRIMARY KEY, asset_id TEXT NOT NULL, root_id TEXT,"
            "relative_path TEXT, source_url TEXT NOT NULL, source_kind TEXT NOT NULL,"
            "state TEXT NOT NULL, file_size INTEGER NOT NULL DEFAULT 0,"
            "modified_ms INTEGER NOT NULL DEFAULT 0, observed_fingerprint TEXT NOT NULL,"
            "download_url TEXT, content_type TEXT, etag TEXT, last_modified TEXT,"
            "accepts_ranges INTEGER NOT NULL DEFAULT 0,"
            "last_seen_at TEXT, created_at TEXT NOT NULL, updated_at TEXT NOT NULL,"
            "FOREIGN KEY(asset_id) REFERENCES media_assets(asset_id),"
            "FOREIGN KEY(root_id) REFERENCES library_roots(root_id),"
            "UNIQUE(root_id, relative_path))"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS favorites ("
            "asset_id TEXT PRIMARY KEY, created_at TEXT NOT NULL,"
            "account_id TEXT NOT NULL DEFAULT '', sync_state TEXT NOT NULL DEFAULT 'local_only',"
            "sync_revision INTEGER NOT NULL DEFAULT 0,"
            "FOREIGN KEY(asset_id) REFERENCES media_assets(asset_id))"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS playback_history ("
            "history_id INTEGER PRIMARY KEY AUTOINCREMENT, asset_id TEXT NOT NULL,"
            "entry_id TEXT, played_at TEXT NOT NULL, position_ms INTEGER NOT NULL DEFAULT 0,"
            "snapshot_title TEXT NOT NULL, snapshot_artist TEXT, snapshot_album TEXT,"
            "snapshot_source_url TEXT, snapshot_cover_url TEXT, snapshot_lyric_url TEXT,"
            "duration_ms INTEGER NOT NULL DEFAULT 0,"
            "account_id TEXT NOT NULL DEFAULT '', sync_state TEXT NOT NULL DEFAULT 'local_only',"
            "sync_revision INTEGER NOT NULL DEFAULT 0,"
            "FOREIGN KEY(asset_id) REFERENCES media_assets(asset_id),"
            "FOREIGN KEY(entry_id) REFERENCES library_entries(entry_id))"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS ignored_entries ("
            "root_id TEXT NOT NULL, relative_path TEXT NOT NULL,"
            "observed_fingerprint TEXT NOT NULL, ignored_at TEXT NOT NULL,"
            "PRIMARY KEY(root_id, relative_path),"
            "FOREIGN KEY(root_id) REFERENCES library_roots(root_id))"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS playlists ("
            "playlist_id TEXT PRIMARY KEY, name TEXT NOT NULL, description TEXT,"
            "cover_path TEXT, created_at TEXT NOT NULL, updated_at TEXT NOT NULL,"
            "account_id TEXT NOT NULL DEFAULT '', sync_state TEXT NOT NULL DEFAULT 'local_only',"
            "sync_revision INTEGER NOT NULL DEFAULT 0)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS playlist_items ("
            "item_id TEXT PRIMARY KEY, playlist_id TEXT NOT NULL, entry_id TEXT,"
            "asset_id TEXT NOT NULL, position INTEGER NOT NULL, snapshot_title TEXT NOT NULL,"
            "snapshot_artist TEXT, snapshot_album TEXT, snapshot_source_url TEXT,"
            "added_at TEXT NOT NULL, account_id TEXT NOT NULL DEFAULT '',"
            "sync_state TEXT NOT NULL DEFAULT 'local_only', sync_revision INTEGER NOT NULL DEFAULT 0,"
            "FOREIGN KEY(playlist_id) REFERENCES playlists(playlist_id)"
            " ON DELETE CASCADE, FOREIGN KEY(entry_id) REFERENCES library_entries(entry_id),"
            "FOREIGN KEY(asset_id) REFERENCES media_assets(asset_id),"
            "UNIQUE(playlist_id, position))"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_assets_content_hash "
                       "ON media_assets(full_content_hash) WHERE full_content_hash IS NOT NULL"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_assets_legacy_id "
                       "ON media_assets(legacy_id) WHERE legacy_id IS NOT NULL"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_entries_source_url ON library_entries(source_url)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_entries_asset ON library_entries(asset_id)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_entries_root_state ON library_entries(root_id, state)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_history_played ON playback_history(played_at DESC)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_playlist_items_asset ON playlist_items(asset_id)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS account_sync_state ("
            "account_id TEXT PRIMARY KEY, cursor_revision INTEGER NOT NULL DEFAULT 0,"
            "updated_at TEXT NOT NULL)"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS sync_outbox ("
            "mutation_id TEXT PRIMARY KEY, account_id TEXT NOT NULL, entity_type TEXT NOT NULL,"
            "entity_id TEXT NOT NULL, base_revision INTEGER NOT NULL DEFAULT 0,"
            "payload_json TEXT NOT NULL, state TEXT NOT NULL DEFAULT 'pending',"
            "attempts INTEGER NOT NULL DEFAULT 0, last_error TEXT,"
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL,"
            "UNIQUE(account_id, entity_type, entity_id))"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS inbox_projection ("
            "message_id TEXT NOT NULL, account_id TEXT NOT NULL, title TEXT NOT NULL,"
            "body TEXT NOT NULL, category TEXT NOT NULL DEFAULT '',"
            "sender TEXT NOT NULL DEFAULT '',received_at TEXT NOT NULL DEFAULT '',"
            "is_read INTEGER NOT NULL DEFAULT 0,"
            "is_archived INTEGER NOT NULL DEFAULT 0,is_deleted INTEGER NOT NULL DEFAULT 0,"
            "revision INTEGER NOT NULL DEFAULT 0,"
            "updated_at TEXT NOT NULL, PRIMARY KEY(message_id, account_id))"),
        QStringLiteral(
            "CREATE TABLE IF NOT EXISTS local_visibility_overrides ("
            "account_id TEXT NOT NULL, entity_type TEXT NOT NULL, entity_id TEXT NOT NULL,"
            "visible INTEGER NOT NULL, updated_at TEXT NOT NULL,"
            "PRIMARY KEY(account_id, entity_type, entity_id))")
    };

    for (const QString& statement : statements)
    {
        if (!execute(database, statement, errorMessage))
        {
            return false;
        }
    }

    QSqlQuery versionQuery(database);
    versionQuery.prepare(QStringLiteral(
        "INSERT INTO library_schema(singleton_id, version, updated_at) VALUES(1, ?, ?) "
        "ON CONFLICT(singleton_id) DO NOTHING"));
    versionQuery.addBindValue(kSchemaVersion);
    versionQuery.addBindValue(nowUtc());
    if (!versionQuery.exec())
    {
        *errorMessage = versionQuery.lastError().text();
        return false;
    }

    const int version = schemaVersion(database, errorMessage);
    if (version == 0)
        return false;

    if (version < 2)
    {
        const bool migrated =
            addColumnIfMissing(database, QStringLiteral("library_roots"),
                               QStringLiteral("server_id"), QStringLiteral("TEXT"),
                               errorMessage)
            && addColumnIfMissing(database, QStringLiteral("library_roots"),
                                  QStringLiteral("catalog_revision"),
                                  QStringLiteral("INTEGER NOT NULL DEFAULT 0"),
                                  errorMessage)
            && addColumnIfMissing(database, QStringLiteral("library_roots"),
                                  QStringLiteral("protocol_version"),
                                  QStringLiteral("INTEGER NOT NULL DEFAULT 0"),
                                  errorMessage)
            && addColumnIfMissing(database, QStringLiteral("library_entries"),
                                  QStringLiteral("download_url"), QStringLiteral("TEXT"),
                                  errorMessage)
            && addColumnIfMissing(database, QStringLiteral("library_entries"),
                                  QStringLiteral("content_type"), QStringLiteral("TEXT"),
                                  errorMessage)
            && addColumnIfMissing(database, QStringLiteral("library_entries"),
                                  QStringLiteral("etag"), QStringLiteral("TEXT"),
                                  errorMessage)
            && addColumnIfMissing(database, QStringLiteral("library_entries"),
                                  QStringLiteral("last_modified"), QStringLiteral("TEXT"),
                                  errorMessage)
            && addColumnIfMissing(database, QStringLiteral("library_entries"),
                                  QStringLiteral("accepts_ranges"),
                                  QStringLiteral("INTEGER NOT NULL DEFAULT 0"),
                                  errorMessage);
        if (!migrated)
        {
            return false;
        }
    }

    if (version < 3)
    {
        const bool migrated =
            addColumnIfMissing(database, QStringLiteral("favorites"),
                               QStringLiteral("account_id"),
                               QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("favorites"),
                                  QStringLiteral("sync_state"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT 'local_only'"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("favorites"),
                                  QStringLiteral("sync_revision"),
                                  QStringLiteral("INTEGER NOT NULL DEFAULT 0"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playlists"),
                                  QStringLiteral("account_id"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playlists"),
                                  QStringLiteral("sync_state"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT 'local_only'"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playlists"),
                                  QStringLiteral("sync_revision"),
                                  QStringLiteral("INTEGER NOT NULL DEFAULT 0"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playlist_items"),
                                  QStringLiteral("account_id"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playlist_items"),
                                  QStringLiteral("sync_state"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT 'local_only'"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playlist_items"),
                                  QStringLiteral("sync_revision"),
                                  QStringLiteral("INTEGER NOT NULL DEFAULT 0"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playback_history"),
                                  QStringLiteral("account_id"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playback_history"),
                                  QStringLiteral("sync_state"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT 'local_only'"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("playback_history"),
                                  QStringLiteral("sync_revision"),
                                  QStringLiteral("INTEGER NOT NULL DEFAULT 0"), errorMessage);
        if (!migrated)
        {
            return false;
        }
    }

    if (version < 4)
    {
        const bool migrated =
            addColumnIfMissing(database, QStringLiteral("inbox_projection"),
                               QStringLiteral("is_archived"),
                               QStringLiteral("INTEGER NOT NULL DEFAULT 0"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("inbox_projection"),
                                  QStringLiteral("is_deleted"),
                                  QStringLiteral("INTEGER NOT NULL DEFAULT 0"), errorMessage);
        if (!migrated)
        {
            return false;
        }
    }

    if (version < 5)
    {
        const bool migrated =
            addColumnIfMissing(database, QStringLiteral("inbox_projection"),
                               QStringLiteral("category"),
                               QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("inbox_projection"),
                                  QStringLiteral("sender"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage)
            && addColumnIfMissing(database, QStringLiteral("inbox_projection"),
                                  QStringLiteral("received_at"),
                                  QStringLiteral("TEXT NOT NULL DEFAULT ''"), errorMessage);
        if (!migrated)
        {
            return false;
        }
    }

    if (!execute(database,
                 QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS "
                                "idx_roots_server_id ON library_roots(server_id) "
                                "WHERE server_id IS NOT NULL"),
                 errorMessage))
    {
        return false;
    }

    // The base DDL also creates the v6 MV tables. Publish a version only once,
    // after all required upgrades succeeded inside the caller's transaction.
    if (version == kSchemaVersion)
        return true;
    QSqlQuery update(database);
    update.prepare(QStringLiteral("UPDATE library_schema SET version=?, updated_at=? WHERE singleton_id=1"));
    update.addBindValue(kSchemaVersion);
    update.addBindValue(nowUtc());
    if (update.exec())
        return true;
    *errorMessage = update.lastError().text();
    return false;
}
}
