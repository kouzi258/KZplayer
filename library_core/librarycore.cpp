#include "librarycore.h"

#include <QCryptographicHash>
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

#include <memory>
#include <algorithm>

namespace
{
constexpr int kSchemaVersion = 6;
constexpr int kFingerprintChunkSize = 64 * 1024;
constexpr int kHistoryLimit = 500;

class ScopedDatabase final
{
public:
    ScopedDatabase(const QString& path, bool readOnly)
        : m_connectionName(QStringLiteral("QtMusicLibrary_%1")
                               .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
        , m_database(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName))
    {
        if (readOnly)
        {
            m_database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        }
        else
        {
            m_database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=3000"));
        }
        m_database.setDatabaseName(path);
    }

    ~ScopedDatabase()
    {
        if (m_database.isValid())
        {
            m_database.close();
        }
        m_database = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_connectionName);
    }

    QSqlDatabase& database()
    {
        return m_database;
    }

private:
    QString m_connectionName;
    QSqlDatabase m_database;
};

QString nowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QString normalizedPath(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
}

QString comparisonPath(QString path)
{
    path = QDir::fromNativeSeparators(QDir::cleanPath(path));
#ifdef Q_OS_WIN
    return path.toLower();
#else
    return path;
#endif
}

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

QString deterministicId(const QString& prefix, const QByteArray& value)
{
    return prefix + QString::fromLatin1(
        QCryptographicHash::hash(value, QCryptographicHash::Sha256).toHex());
}

QString rootKindText(LibraryRootKind kind)
{
    switch (kind)
    {
    case LibraryRootKind::Managed:
        return QStringLiteral("managed");
    case LibraryRootKind::Removable:
        return QStringLiteral("removable");
    case LibraryRootKind::Remote:
        return QStringLiteral("remote");
    case LibraryRootKind::Reference:
    default:
        return QStringLiteral("reference");
    }
}

LibraryRootKind rootKindFromText(const QString& text)
{
    if (text == QStringLiteral("managed"))
    {
        return LibraryRootKind::Managed;
    }
    if (text == QStringLiteral("removable"))
    {
        return LibraryRootKind::Removable;
    }
    if (text == QStringLiteral("remote"))
    {
        return LibraryRootKind::Remote;
    }
    return LibraryRootKind::Reference;
}

bool execute(QSqlDatabase& database, const QString& sql, QString* errorMessage)
{
    QSqlQuery query(database);
    if (query.exec(sql))
    {
        return true;
    }
    if (errorMessage)
    {
        *errorMessage = query.lastError().text();
    }
    return false;
}

bool columnExists(
    QSqlDatabase& database,
    const QString& tableName,
    const QString& columnName)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(tableName)))
    {
        return false;
    }
    while (query.next())
    {
        if (query.value(1).toString() == columnName)
        {
            return true;
        }
    }
    return false;
}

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

std::unique_ptr<ScopedDatabase> openDatabase(
    const QString& path,
    bool readOnly,
    QString* errorMessage)
{
    auto connection = std::make_unique<ScopedDatabase>(path, readOnly);
    if (!connection->database().open())
    {
        if (errorMessage)
        {
            *errorMessage = connection->database().lastError().text();
        }
        return {};
    }
    execute(connection->database(), QStringLiteral("PRAGMA foreign_keys = ON"), nullptr);
    execute(connection->database(), QStringLiteral("PRAGMA busy_timeout = 3000"), nullptr);
    return connection;
}

bool isSupportedAudioFile(const QString& path)
{
    static const QSet<QString> extensions = {
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("wav"),
        QStringLiteral("m4a"), QStringLiteral("ogg"), QStringLiteral("aac"),
        QStringLiteral("wma"), QStringLiteral("mpga")
    };
    return extensions.contains(QFileInfo(path).suffix().toLower());
}

QString sampledFingerprint(const QString& path, QString* errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorMessage)
        {
            *errorMessage = file.errorString();
        }
        return {};
    }

    const qint64 size = file.size();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArrayLiteral("qtmusic-sampled-fingerprint-v1"));
    hash.addData(QByteArray::number(size));

    const QList<qint64> offsets = {
        0,
        qMax<qint64>(0, (size / 2) - (kFingerprintChunkSize / 2)),
        qMax<qint64>(0, size - kFingerprintChunkSize)
    };
    QSet<qint64> visited;
    for (const qint64 offset : offsets)
    {
        if (visited.contains(offset))
        {
            continue;
        }
        visited.insert(offset);
        if (!file.seek(offset))
        {
            if (errorMessage)
            {
                *errorMessage = file.errorString();
            }
            return {};
        }
        hash.addData(QByteArray::number(offset));
        hash.addData(file.read(kFingerprintChunkSize));
        if (file.error() != QFileDevice::NoError)
        {
            if (errorMessage)
            {
                *errorMessage = file.errorString();
            }
            return {};
        }
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString fullContentHash(const QString& path, QString* errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorMessage)
        {
            *errorMessage = file.errorString();
        }
        return {};
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd())
    {
        const QByteArray chunk = file.read(1024 * 1024);
        if (file.error() != QFileDevice::NoError)
        {
            if (errorMessage)
            {
                *errorMessage = file.errorString();
            }
            return {};
        }
        hash.addData(chunk);
    }
    return QString::fromLatin1(hash.result().toHex());
}

void metadataFromFileName(
    const QString& path,
    QString* title,
    QString* artist,
    QString* album)
{
    const QString baseName = QFileInfo(path).completeBaseName();
    const int separator = baseName.indexOf(QLatin1Char('-'));
    if (separator > 0 && separator < baseName.size() - 1)
    {
        *artist = baseName.left(separator).trimmed();
        *title = baseName.mid(separator + 1).trimmed();
    }
    else
    {
        *title = baseName.trimmed();
        *artist = QStringLiteral("未知歌手");
    }
    if (title->isEmpty())
    {
        *title = QStringLiteral("未知歌曲");
    }
    *album = QStringLiteral("未知专辑");
}

QString relativePathForRoot(const QString& filePath, const QString& rootPath)
{
    return QDir::fromNativeSeparators(QDir(rootPath).relativeFilePath(filePath));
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

    QSqlQuery readVersion(database);
    if (!readVersion.exec(QStringLiteral(
            "SELECT version FROM library_schema WHERE singleton_id = 1"))
        || !readVersion.next())
    {
        *errorMessage = readVersion.lastError().text();
        return false;
    }
    int version = readVersion.value(0).toInt();
    if (version > kSchemaVersion)
    {
        *errorMessage = QStringLiteral("资料库 schema 版本高于当前客户端");
        return false;
    }

    if (version < 1)
    {
        *errorMessage = QStringLiteral("资料库 schema 版本无效");
        return false;
    }

    if (version == 1)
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
        QSqlQuery updateVersion(database);
        updateVersion.prepare(QStringLiteral(
            "UPDATE library_schema SET version=?, updated_at=? WHERE singleton_id=1"));
        updateVersion.addBindValue(2);
        updateVersion.addBindValue(nowUtc());
        if (!updateVersion.exec())
        {
            *errorMessage = updateVersion.lastError().text();
            return false;
        }
        version = 2;
    }

    if (version == 2)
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
        QSqlQuery updateVersion(database);
        updateVersion.prepare(QStringLiteral(
            "UPDATE library_schema SET version=?, updated_at=? WHERE singleton_id=1"));
        updateVersion.addBindValue(3);
        updateVersion.addBindValue(nowUtc());
        if (!updateVersion.exec())
        {
            *errorMessage = updateVersion.lastError().text();
            return false;
        }
        version = 3;
    }

    if (version == 3)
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
        QSqlQuery updateVersion(database);
        updateVersion.prepare(QStringLiteral(
            "UPDATE library_schema SET version=?, updated_at=? WHERE singleton_id=1"));
        updateVersion.addBindValue(4);
        updateVersion.addBindValue(nowUtc());
        if (!updateVersion.exec())
        {
            *errorMessage = updateVersion.lastError().text();
            return false;
        }
        version = 4;
    }

    if (version == 4)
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
        QSqlQuery updateVersion(database);
        updateVersion.prepare(QStringLiteral(
            "UPDATE library_schema SET version=?, updated_at=? WHERE singleton_id=1"));
        updateVersion.addBindValue(5);
        updateVersion.addBindValue(nowUtc());
        if (!updateVersion.exec())
        {
            *errorMessage = updateVersion.lastError().text();
            return false;
        }
        version = 5;
    }
    if (version == 5)
    {
        QSqlQuery updateVersion(database);
        updateVersion.prepare(QStringLiteral("UPDATE library_schema SET version=6, updated_at=? WHERE singleton_id=1"));
        updateVersion.addBindValue(nowUtc());
        if (!updateVersion.exec()) {
            *errorMessage = updateVersion.lastError().text();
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
    return true;
}

bool ensureRoot(
    QSqlDatabase& database,
    LibraryRootSpec spec,
    QString* errorMessage)
{
    spec.path = normalizedPath(spec.path);
    if (spec.rootId.trimmed().isEmpty())
    {
        spec.rootId = deterministicId(QStringLiteral("root_"),
                                      comparisonPath(spec.path).toUtf8());
    }
    const QString now = nowUtc();
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO library_roots(root_id, path, kind, recursive, state, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(root_id) DO UPDATE SET path=excluded.path, kind=excluded.kind, "
        "recursive=excluded.recursive, updated_at=excluded.updated_at"));
    query.addBindValue(spec.rootId);
    query.addBindValue(spec.path);
    query.addBindValue(rootKindText(spec.kind));
    query.addBindValue(spec.recursive ? 1 : 0);
    query.addBindValue(QFileInfo::exists(spec.path) ? QStringLiteral("available")
                                                    : QStringLiteral("offline"));
    query.addBindValue(now);
    query.addBindValue(now);
    if (!query.exec())
    {
        *errorMessage = query.lastError().text();
        return false;
    }
    return true;
}

struct EntryInput
{
    QString rootId;
    QString relativePath;
    QString sourceUrl;
    QString fingerprint;
    QString fullContentHash;
    QString legacyId;
    QString title;
    QString artist;
    QString album;
    QString coverUrl;
    QString lyricUrl;
    QString quality;
    qint64 durationMs = 0;
    qint64 fileSize = 0;
    qint64 modifiedMs = 0;
    bool titleAuthoritative = false;
    bool artistAuthoritative = false;
    bool albumAuthoritative = false;
    bool durationAuthoritative = false;
    bool available = false;
};

QString assetIdForInput(
    QSqlDatabase& database,
    const EntryInput& input,
    QString* errorMessage)
{
    if (!input.fullContentHash.isEmpty())
    {
        QSqlQuery existing(database);
        existing.prepare(QStringLiteral(
            "SELECT asset_id FROM media_assets WHERE full_content_hash=? LIMIT 1"));
        existing.addBindValue(input.fullContentHash);
        if (!existing.exec())
        {
            if (errorMessage)
            {
                *errorMessage = existing.lastError().text();
            }
            return {};
        }
        if (existing.next())
        {
            return existing.value(0).toString();
        }
    }
    if (!input.fingerprint.isEmpty())
    {
        QSqlQuery existing(database);
        existing.prepare(QStringLiteral(
            "SELECT asset_id,full_content_hash FROM media_assets "
            "WHERE content_fingerprint=? LIMIT 1"));
        existing.addBindValue(input.fingerprint);
        if (!existing.exec())
        {
            if (errorMessage)
            {
                *errorMessage = existing.lastError().text();
            }
            return {};
        }
        if (existing.next())
        {
            const QString existingHash = existing.value(1).toString();
            if (input.fullContentHash.isEmpty()
                || existingHash.isEmpty()
                || existingHash == input.fullContentHash)
            {
                return existing.value(0).toString();
            }
        }
    }
    const QString identity = input.fullContentHash.isEmpty()
        ? input.fingerprint
        : input.fullContentHash;
    return deterministicId(QStringLiteral("asset_"), identity.toUtf8());
}

bool upsertAsset(QSqlDatabase& database, const EntryInput& input, QString* errorMessage)
{
    const QString assetId = assetIdForInput(database, input, errorMessage);
    if (assetId.isEmpty())
    {
        return false;
    }
    const QString versionTag = QStringLiteral("%1:%2:%3")
        .arg(input.fingerprint)
        .arg(input.fileSize)
        .arg(input.modifiedMs);
    QString persistedFingerprint = input.fingerprint;
    QSqlQuery collision(database);
    collision.prepare(QStringLiteral(
        "SELECT asset_id,full_content_hash FROM media_assets "
        "WHERE content_fingerprint=? LIMIT 1"));
    collision.addBindValue(input.fingerprint);
    if (!collision.exec())
    {
        *errorMessage = collision.lastError().text();
        return false;
    }
    if (collision.next()
        && collision.value(0).toString() != assetId
        && !input.fullContentHash.isEmpty()
        && !collision.value(1).toString().isEmpty()
        && collision.value(1).toString() != input.fullContentHash)
    {
        persistedFingerprint = deterministicId(
            QStringLiteral("sample_"),
            (input.fingerprint + QLatin1Char('|') + input.fullContentHash).toUtf8());
    }
    const QString now = nowUtc();
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO media_assets(asset_id, content_fingerprint, full_content_hash, legacy_id, title, artist, album, "
        "duration_ms, cover_url, lyric_url, quality, version_tag, created_at, updated_at) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(asset_id) DO UPDATE SET "
        "legacy_id=COALESCE(media_assets.legacy_id, excluded.legacy_id), "
        "title=CASE WHEN ?<>0 OR media_assets.title='' THEN excluded.title ELSE media_assets.title END, "
        "artist=CASE WHEN ?<>0 OR media_assets.artist='' THEN excluded.artist ELSE media_assets.artist END, "
        "album=CASE WHEN ?<>0 OR media_assets.album='' THEN excluded.album ELSE media_assets.album END, "
        "duration_ms=CASE WHEN ?<>0 OR media_assets.duration_ms=0 THEN excluded.duration_ms ELSE media_assets.duration_ms END, "
        "full_content_hash=COALESCE(media_assets.full_content_hash, excluded.full_content_hash), "
        "version_tag=excluded.version_tag, updated_at=excluded.updated_at"));
    query.addBindValue(assetId);
    query.addBindValue(persistedFingerprint);
    query.addBindValue(input.fullContentHash.isEmpty()
                           ? QVariant()
                           : QVariant(input.fullContentHash));
    query.addBindValue(input.legacyId.isEmpty() ? QVariant() : QVariant(input.legacyId));
    query.addBindValue(input.title);
    query.addBindValue(input.artist);
    query.addBindValue(input.album);
    query.addBindValue(input.durationMs);
    query.addBindValue(input.coverUrl);
    query.addBindValue(input.lyricUrl);
    query.addBindValue(input.quality);
    query.addBindValue(versionTag);
    query.addBindValue(now);
    query.addBindValue(now);
    query.addBindValue(input.titleAuthoritative ? 1 : 0);
    query.addBindValue(input.artistAuthoritative ? 1 : 0);
    query.addBindValue(input.albumAuthoritative ? 1 : 0);
    query.addBindValue(input.durationAuthoritative ? 1 : 0);
    if (!query.exec())
    {
        *errorMessage = query.lastError().text();
        return false;
    }
    return true;
}

bool upsertEntry(
    QSqlDatabase& database,
    const EntryInput& input,
    LibraryReconcileResult* stats,
    QString* entryIdOut,
    QString* errorMessage)
{
    if (!upsertAsset(database, input, errorMessage))
    {
        return false;
    }
    const QString assetId = assetIdForInput(database, input, errorMessage);
    if (assetId.isEmpty())
    {
        return false;
    }
    const QString state = input.available ? QStringLiteral("available") : QStringLiteral("offline");
    const QString now = nowUtc();

    QSqlQuery existing(database);
    existing.prepare(QStringLiteral(
        "SELECT entry_id, asset_id FROM library_entries "
        "WHERE root_id = ? AND relative_path = ?"));
    existing.addBindValue(input.rootId);
    existing.addBindValue(input.relativePath);
    if (!existing.exec())
    {
        *errorMessage = existing.lastError().text();
        return false;
    }
    if (existing.next())
    {
        const QString entryId = existing.value(0).toString();
        const bool changed = existing.value(1).toString() != assetId;
        QSqlQuery update(database);
        update.prepare(QStringLiteral(
            "UPDATE library_entries SET asset_id=?, source_url=?, state=?, file_size=?, "
            "modified_ms=?, observed_fingerprint=?, last_seen_at=?, updated_at=? WHERE entry_id=?"));
        update.addBindValue(assetId);
        update.addBindValue(input.sourceUrl);
        update.addBindValue(state);
        update.addBindValue(input.fileSize);
        update.addBindValue(input.modifiedMs);
        update.addBindValue(input.fingerprint);
        update.addBindValue(now);
        update.addBindValue(now);
        update.addBindValue(entryId);
        if (!update.exec())
        {
            *errorMessage = update.lastError().text();
            return false;
        }
        if (changed && stats)
        {
            ++stats->changed;
        }
        *entryIdOut = entryId;
        return true;
    }

    QSqlQuery moved(database);
    moved.prepare(QStringLiteral(
        "SELECT entry_id FROM library_entries WHERE root_id=? AND asset_id=? "
        "AND state IN ('offline', 'unseen') "
        "ORDER BY updated_at DESC LIMIT 1"));
    moved.addBindValue(input.rootId);
    moved.addBindValue(assetId);
    if (!moved.exec())
    {
        *errorMessage = moved.lastError().text();
        return false;
    }
    if (moved.next())
    {
        const QString entryId = moved.value(0).toString();
        QSqlQuery update(database);
        update.prepare(QStringLiteral(
            "UPDATE library_entries SET relative_path=?, source_url=?, state=?, file_size=?, "
            "modified_ms=?, observed_fingerprint=?, last_seen_at=?, updated_at=? WHERE entry_id=?"));
        update.addBindValue(input.relativePath);
        update.addBindValue(input.sourceUrl);
        update.addBindValue(state);
        update.addBindValue(input.fileSize);
        update.addBindValue(input.modifiedMs);
        update.addBindValue(input.fingerprint);
        update.addBindValue(now);
        update.addBindValue(now);
        update.addBindValue(entryId);
        if (!update.exec())
        {
            *errorMessage = update.lastError().text();
            return false;
        }
        if (stats)
        {
            ++stats->moved;
        }
        *entryIdOut = entryId;
        return true;
    }

    const QString entryId = QStringLiteral("entry_")
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlQuery insert(database);
    insert.prepare(QStringLiteral(
        "INSERT INTO library_entries(entry_id, asset_id, root_id, relative_path, source_url, "
        "source_kind, state, file_size, modified_ms, observed_fingerprint, last_seen_at, "
        "created_at, updated_at) VALUES(?, ?, ?, ?, ?, 'local', ?, ?, ?, ?, ?, ?, ?)"));
    insert.addBindValue(entryId);
    insert.addBindValue(assetId);
    insert.addBindValue(input.rootId);
    insert.addBindValue(input.relativePath);
    insert.addBindValue(input.sourceUrl);
    insert.addBindValue(state);
    insert.addBindValue(input.fileSize);
    insert.addBindValue(input.modifiedMs);
    insert.addBindValue(input.fingerprint);
    insert.addBindValue(now);
    insert.addBindValue(now);
    insert.addBindValue(now);
    if (!insert.exec())
    {
        *errorMessage = insert.lastError().text();
        return false;
    }
    if (stats)
    {
        ++stats->inserted;
    }
    *entryIdOut = entryId;
    return true;
}

bool migrationCompleted(QSqlDatabase& database, const QString& migrationId)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "SELECT 1 FROM migration_journal WHERE migration_id=?"));
    query.addBindValue(migrationId);
    return query.exec() && query.next();
}

bool tableExists(QSqlDatabase& database, const QString& tableName)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name=?"));
    query.addBindValue(tableName);
    return query.exec() && query.next();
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

bool migrateLegacyMusicInfo(
    QSqlDatabase& libraryDatabase,
    const LibraryOpenOptions& options,
    QString* errorMessage)
{
    const QString migrationId = QStringLiteral("legacy_music_info_v1");
    if (migrationCompleted(libraryDatabase, migrationId))
    {
        return true;
    }
    if (options.legacyDatabasePaths.isEmpty())
    {
        return true;
    }

    QSet<QString> seenSources;
    for (const QString& candidate : options.legacyDatabasePaths)
    {
        const QString sourcePath = normalizedPath(candidate);
        const QString identity = comparisonPath(sourcePath);
        if (seenSources.contains(identity) || !QFileInfo(sourcePath).isFile())
        {
            continue;
        }
        seenSources.insert(identity);

        QString openError;
        auto legacy = openDatabase(sourcePath, true, &openError);
        if (!legacy)
        {
            *errorMessage = QStringLiteral("无法只读打开旧曲库 %1: %2")
                .arg(sourcePath, openError);
            return false;
        }
        if (!tableExists(legacy->database(), QStringLiteral("MusicInfo")))
        {
            continue;
        }

        QSqlQuery rows(legacy->database());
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

            QString entryId;
            if (!upsertEntry(libraryDatabase, input, nullptr, &entryId, errorMessage))
            {
                return false;
            }
            const QString assetId = deterministicId(
                QStringLiteral("asset_"), input.fingerprint.toUtf8());
            if (liked && !insertFavorite(libraryDatabase, assetId, errorMessage))
            {
                return false;
            }
            if (history && !insertHistory(
                    libraryDatabase, assetId, entryId, input, errorMessage))
            {
                return false;
            }
        }
    }

    QSqlQuery journal(libraryDatabase);
    journal.prepare(QStringLiteral(
        "INSERT INTO migration_journal(migration_id, completed_at, details) VALUES(?, ?, ?)"));
    journal.addBindValue(migrationId);
    journal.addBindValue(nowUtc());
    journal.addBindValue(QStringLiteral("MusicInfo imported read-only"));
    if (!journal.exec())
    {
        *errorMessage = journal.lastError().text();
        return false;
    }
    return true;
}

bool migrateLegacyPlaylists(
    QSqlDatabase& libraryDatabase,
    const LibraryOpenOptions& options,
    QString* errorMessage)
{
    const QString migrationId = QStringLiteral("legacy_playlist_store_v1");
    if (migrationCompleted(libraryDatabase, migrationId))
    {
        return true;
    }
    if (options.legacyPlaylistDatabasePaths.isEmpty())
    {
        return true;
    }

    QSet<QString> seenSources;
    for (const QString& candidate : options.legacyPlaylistDatabasePaths)
    {
        const QString sourcePath = normalizedPath(candidate);
        const QString sourceIdentity = comparisonPath(sourcePath);
        if (seenSources.contains(sourceIdentity) || !QFileInfo(sourcePath).isFile())
        {
            continue;
        }
        seenSources.insert(sourceIdentity);
        QString openError;
        auto legacy = openDatabase(sourcePath, true, &openError);
        if (!legacy)
        {
            *errorMessage = QStringLiteral("无法只读打开旧歌单 %1: %2")
                .arg(sourcePath, openError);
            return false;
        }
        if (!tableExists(legacy->database(), QStringLiteral("playlists"))
            || !tableExists(legacy->database(), QStringLiteral("playlist_songs")))
        {
            continue;
        }

        QHash<int, QString> playlistIds;
        QSqlQuery playlists(legacy->database());
        if (!playlists.exec(QStringLiteral(
                "SELECT id,name,description,cover_path,created_at,updated_at FROM playlists")))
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

        QSqlQuery songs(legacy->database());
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
            QString assetId;
            QString entryId;
            QSqlQuery find(libraryDatabase);
            find.prepare(QStringLiteral(
                "SELECT a.asset_id,COALESCE(e.entry_id,'') FROM media_assets a "
                "LEFT JOIN library_entries e ON e.asset_id=a.asset_id "
                "WHERE a.legacy_id=? OR e.source_url=? LIMIT 1"));
            find.addBindValue(legacyMusicId);
            find.addBindValue(encodedSource);
            if (find.exec() && find.next())
            {
                assetId = find.value(0).toString();
                entryId = find.value(1).toString();
            }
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
    }

    QSqlQuery journal(libraryDatabase);
    journal.prepare(QStringLiteral(
        "INSERT INTO migration_journal(migration_id,completed_at,details) VALUES(?,?,?)"));
    journal.addBindValue(migrationId);
    journal.addBindValue(nowUtc());
    journal.addBindValue(QStringLiteral("playlist_module.db imported read-only"));
    if (!journal.exec())
    {
        *errorMessage = journal.lastError().text();
        return false;
    }
    return true;
}

QString remoteRootId(const QString& serverId)
{
    return deterministicId(QStringLiteral("remote_root_"), serverId.toUtf8());
}

QString remoteEntryId(const QString& serverId, const QString& mediaId)
{
    return deterministicId(
        QStringLiteral("remote_entry_"),
        serverId.toUtf8() + '\0' + mediaId.toUtf8());
}

QString remoteAssetId(
    const QString& serverId,
    const QString& mediaId,
    const QString& versionTag)
{
    return deterministicId(
        QStringLiteral("remote_asset_"),
        serverId.toUtf8() + '\0' + mediaId.toUtf8()
            + '\0' + versionTag.toUtf8());
}

QString remoteFingerprint(
    const QString& serverId,
    const QString& mediaId,
    const QString& versionTag)
{
    return deterministicId(
        QStringLiteral("remote:"),
        serverId.toUtf8() + '\0' + mediaId.toUtf8()
            + '\0' + versionTag.toUtf8());
}

bool validateRemoteIdentity(
    const QString& serverId,
    int protocolVersion,
    qint64 revision,
    QString* errorMessage)
{
    if (serverId.trimmed().isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端服务器 ID 为空");
        }
        return false;
    }
    if (protocolVersion <= 0)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端目录协议版本无效");
        }
        return false;
    }
    if (revision < 0)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端目录 revision 无效");
        }
        return false;
    }
    return true;
}

bool ensureRemoteRoot(
    QSqlDatabase& database,
    const QString& serverId,
    int protocolVersion,
    QString* errorMessage)
{
    const QString rootId = remoteRootId(serverId);
    const QString now = nowUtc();
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO library_roots("
        "root_id,path,kind,recursive,state,last_scanned_at,server_id,"
        "catalog_revision,protocol_version,created_at,updated_at) "
        "VALUES(?,?,'remote',0,'available',?,?,0,?,?,?) "
        "ON CONFLICT(root_id) DO UPDATE SET "
        "state='available',last_scanned_at=excluded.last_scanned_at,"
        "protocol_version=excluded.protocol_version,updated_at=excluded.updated_at"));
    query.addBindValue(rootId);
    query.addBindValue(QStringLiteral("lan://catalog/%1").arg(rootId));
    query.addBindValue(now);
    query.addBindValue(serverId);
    query.addBindValue(protocolVersion);
    query.addBindValue(now);
    query.addBindValue(now);
    if (!query.exec())
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    return true;
}

bool upsertRemoteEntry(
    QSqlDatabase& database,
    const QString& serverId,
    const RemoteCatalogEntry& entry,
    QString* errorMessage)
{
    const QString rootId = remoteRootId(serverId);
    const QString entryId = remoteEntryId(serverId, entry.mediaId);
    QString assetId;
    if (!entry.contentHash.isEmpty())
    {
        QSqlQuery exact(database);
        exact.prepare(QStringLiteral(
            "SELECT asset_id FROM media_assets WHERE full_content_hash=? LIMIT 1"));
        exact.addBindValue(entry.contentHash);
        if (!exact.exec())
        {
            if (errorMessage)
            {
                *errorMessage = exact.lastError().text();
            }
            return false;
        }
        if (exact.next())
        {
            assetId = exact.value(0).toString();
        }
    }
    if (assetId.isEmpty())
    {
        assetId = remoteAssetId(serverId, entry.mediaId, entry.versionTag);
    }
    const QString fingerprint = remoteFingerprint(
        serverId, entry.mediaId, entry.versionTag);
    const QString now = nowUtc();

    QString previousAssetId;
    QSqlQuery previous(database);
    previous.prepare(QStringLiteral(
        "SELECT asset_id FROM library_entries WHERE entry_id=?"));
    previous.addBindValue(entryId);
    if (!previous.exec())
    {
        if (errorMessage)
        {
            *errorMessage = previous.lastError().text();
        }
        return false;
    }
    if (previous.next())
    {
        previousAssetId = previous.value(0).toString();
    }

    QSqlQuery asset(database);
    asset.prepare(QStringLiteral(
        "INSERT INTO media_assets("
        "asset_id,content_fingerprint,full_content_hash,legacy_id,title,artist,album,duration_ms,"
        "cover_url,lyric_url,quality,version_tag,created_at,updated_at) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(asset_id) DO UPDATE SET "
        "title=excluded.title,artist=excluded.artist,album=excluded.album,"
        "duration_ms=excluded.duration_ms,cover_url=excluded.cover_url,"
        "lyric_url=excluded.lyric_url,quality=excluded.quality,"
        "full_content_hash=COALESCE(media_assets.full_content_hash, excluded.full_content_hash),"
        "version_tag=excluded.version_tag,updated_at=excluded.updated_at"));
    asset.addBindValue(assetId);
    asset.addBindValue(fingerprint);
    asset.addBindValue(entry.contentHash.isEmpty()
                           ? QVariant()
                           : QVariant(entry.contentHash));
    asset.addBindValue(entry.mediaId);
    asset.addBindValue(entry.title);
    asset.addBindValue(entry.artist);
    asset.addBindValue(entry.album);
    asset.addBindValue(entry.durationMs);
    asset.addBindValue(entry.coverUrl);
    asset.addBindValue(entry.lyricUrl);
    asset.addBindValue(entry.quality);
    asset.addBindValue(entry.versionTag);
    asset.addBindValue(now);
    asset.addBindValue(now);
    if (!asset.exec())
    {
        if (errorMessage)
        {
            *errorMessage = asset.lastError().text();
        }
        return false;
    }

    if (!previousAssetId.isEmpty() && previousAssetId != assetId)
    {
        QSqlQuery migrateFavorite(database);
        migrateFavorite.prepare(QStringLiteral(
            "INSERT OR IGNORE INTO favorites(asset_id,created_at) "
            "SELECT ?,created_at FROM favorites WHERE asset_id=?"));
        migrateFavorite.addBindValue(assetId);
        migrateFavorite.addBindValue(previousAssetId);
        if (!migrateFavorite.exec())
        {
            if (errorMessage)
            {
                *errorMessage = migrateFavorite.lastError().text();
            }
            return false;
        }
        QSqlQuery retireFavorite(database);
        retireFavorite.prepare(QStringLiteral(
            "DELETE FROM favorites WHERE asset_id=? AND "
            "EXISTS(SELECT 1 FROM favorites WHERE asset_id=?)"));
        retireFavorite.addBindValue(previousAssetId);
        retireFavorite.addBindValue(assetId);
        if (!retireFavorite.exec())
        {
            if (errorMessage)
            {
                *errorMessage = retireFavorite.lastError().text();
            }
            return false;
        }
    }

    QSqlQuery projected(database);
    projected.prepare(QStringLiteral(
        "INSERT INTO library_entries("
        "entry_id,asset_id,root_id,relative_path,source_url,source_kind,state,"
        "file_size,modified_ms,observed_fingerprint,download_url,content_type,"
        "etag,last_modified,accepts_ranges,last_seen_at,created_at,updated_at) "
        "VALUES(?,?,?,?,?,'remote','available',?,0,?,?,?,?,?,?,?, ?,?) "
        "ON CONFLICT(entry_id) DO UPDATE SET "
        "asset_id=excluded.asset_id,root_id=excluded.root_id,"
        "relative_path=excluded.relative_path,source_url=excluded.source_url,"
        "source_kind='remote',state='available',file_size=excluded.file_size,"
        "observed_fingerprint=excluded.observed_fingerprint,"
        "download_url=excluded.download_url,content_type=excluded.content_type,"
        "etag=excluded.etag,last_modified=excluded.last_modified,"
        "accepts_ranges=excluded.accepts_ranges,last_seen_at=excluded.last_seen_at,"
        "updated_at=excluded.updated_at"));
    projected.addBindValue(entryId);
    projected.addBindValue(assetId);
    projected.addBindValue(rootId);
    projected.addBindValue(entry.mediaId);
    projected.addBindValue(entry.streamUrl.toString(QUrl::FullyEncoded));
    projected.addBindValue(entry.fileSize);
    projected.addBindValue(fingerprint);
    projected.addBindValue(entry.downloadUrl.isValid()
                               ? entry.downloadUrl.toString(QUrl::FullyEncoded)
                               : QString());
    projected.addBindValue(entry.contentType);
    projected.addBindValue(entry.etag);
    projected.addBindValue(entry.lastModified);
    projected.addBindValue(entry.acceptsRanges ? 1 : 0);
    projected.addBindValue(now);
    projected.addBindValue(now);
    projected.addBindValue(now);
    if (!projected.exec())
    {
        if (errorMessage)
        {
            *errorMessage = projected.lastError().text();
        }
        return false;
    }
    return true;
}

bool tombstoneRemoteEntry(
    QSqlDatabase& database,
    const QString& serverId,
    const QString& mediaId,
    QString* errorMessage)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "UPDATE library_entries SET state='removed',updated_at=? "
        "WHERE entry_id=? AND root_id=?"));
    query.addBindValue(nowUtc());
    query.addBindValue(remoteEntryId(serverId, mediaId));
    query.addBindValue(remoteRootId(serverId));
    if (!query.exec())
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    return true;
}

bool advanceRemoteRevision(
    QSqlDatabase& database,
    const QString& serverId,
    qint64 revision,
    QString* errorMessage)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "UPDATE library_roots SET catalog_revision=?,state='available',"
        "last_scanned_at=?,updated_at=? WHERE server_id=?"));
    const QString now = nowUtc();
    query.addBindValue(revision);
    query.addBindValue(now);
    query.addBindValue(now);
    query.addBindValue(serverId);
    if (!query.exec() || query.numRowsAffected() != 1)
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text().isEmpty()
                ? QStringLiteral("远端目录根不存在")
                : query.lastError().text();
        }
        return false;
    }
    return true;
}

LibraryTrack trackFromQuery(const QSqlQuery& query)
{
    LibraryTrack track;
    track.assetId = query.value(0).toString();
    track.entryId = query.value(1).toString();
    track.legacyId = query.value(2).toString();
    track.title = query.value(3).toString();
    track.artist = query.value(4).toString();
    track.album = query.value(5).toString();
    track.durationMs = query.value(6).toLongLong();
    track.coverUrl = query.value(7).toString();
    track.lyricUrl = query.value(8).toString();
    track.quality = query.value(9).toString();
    track.sourceUrl = QUrl::fromEncoded(query.value(10).toString().toUtf8());
    track.available = query.value(11).toString() == QStringLiteral("available");
    track.favorite = query.value(12).toInt() != 0;
    track.playedAt = QDateTime::fromString(query.value(13).toString(), Qt::ISODateWithMs);
    track.downloadUrl = QUrl::fromEncoded(query.value(14).toString().toUtf8());
    track.fileSize = query.value(15).isNull() ? -1 : query.value(15).toLongLong();
    track.contentType = query.value(16).toString();
    track.acceptsRanges = query.value(17).toBool();
    track.etag = query.value(18).toString();
    track.lastModified = query.value(19).toString();
    track.versionTag = query.value(20).toString();
    track.contentHash = query.value(21).toString();
    track.requestContextId = query.value(22).toString();
    track.hasLocalSource = query.value(23).toBool();
    track.hasServerSource = query.value(24).toBool();
    track.downloadComplete = query.value(25).toBool();
    track.favoriteSyncState = query.value(26).toString();
    return track;
}
}

LibraryCore::LibraryCore() = default;

LibraryOpenResult LibraryCore::open(const LibraryOpenOptions& options)
{
    LibraryOpenResult result;
    m_ready = false;
    m_readOnly = options.readOnly;
    m_databasePath = normalizedPath(options.databasePath);
    m_metadataReader = options.metadataReader;

    if (!m_readOnly && !QDir().mkpath(QFileInfo(m_databasePath).absolutePath()))
    {
        result.message = QStringLiteral("无法创建 LibraryCore 数据目录");
        return result;
    }

    QString error;
    auto connection = openDatabase(m_databasePath, m_readOnly, &error);
    if (!connection)
    {
        result.message = QStringLiteral("无法打开 LibraryCore: %1").arg(error);
        return result;
    }
    QSqlDatabase& database = connection->database();

    if (m_readOnly)
    {
        if (!tableExists(database, QStringLiteral("library_schema")))
        {
            result.message = QStringLiteral("只读模式中不存在可用的 LibraryCore schema");
            return result;
        }
        m_ready = true;
        result.status = LibraryOpenStatus::Ready;
        return result;
    }

    execute(database, QStringLiteral("PRAGMA journal_mode = WAL"), nullptr);
    if (!database.transaction())
    {
        result.message = database.lastError().text();
        return result;
    }
    if (!createSchema(database, &error))
    {
        database.rollback();
        result.message = QStringLiteral("LibraryCore schema 初始化失败: %1").arg(error);
        return result;
    }
    for (LibraryRootSpec root : options.roots)
    {
        if (!ensureRoot(database, root, &error))
        {
            database.rollback();
            result.message = QStringLiteral("资料库根目录初始化失败: %1").arg(error);
            return result;
        }
    }
    if (!migrateLegacyMusicInfo(database, options, &error))
    {
        database.rollback();
        result.message = QStringLiteral("旧曲库迁移失败: %1").arg(error);
        return result;
    }
    if (!migrateLegacyPlaylists(database, options, &error))
    {
        database.rollback();
        result.message = QStringLiteral("旧歌单迁移失败: %1").arg(error);
        return result;
    }
    if (!database.commit())
    {
        result.message = QStringLiteral("LibraryCore 事务提交失败: %1")
            .arg(database.lastError().text());
        return result;
    }

    m_ready = true;
    result.status = LibraryOpenStatus::Ready;
    return result;
}

bool LibraryCore::isReady() const
{
    return m_ready;
}

QString LibraryCore::databasePath() const
{
    return m_databasePath;
}

QList<LibraryRoot> LibraryCore::roots(QString* errorMessage) const
{
    QList<LibraryRoot> result;
    if (!m_ready)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 未就绪");
        }
        return result;
    }

    auto connection = openDatabase(m_databasePath, true, errorMessage);
    if (!connection)
    {
        return result;
    }
    QSqlQuery query(connection->database());
    if (!query.exec(QStringLiteral(
            "SELECT root_id, path, kind, recursive, state, last_scanned_at, "
            "COALESCE(server_id,''), catalog_revision, protocol_version "
            "FROM library_roots ORDER BY created_at")))
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return result;
    }
    while (query.next())
    {
        LibraryRoot root;
        root.rootId = query.value(0).toString();
        root.path = query.value(1).toString();
        root.kind = rootKindFromText(query.value(2).toString());
        root.recursive = query.value(3).toBool();
        root.available = query.value(4).toString() == QStringLiteral("available");
        root.lastScannedAt = QDateTime::fromString(query.value(5).toString(), Qt::ISODateWithMs);
        root.serverId = query.value(6).toString();
        root.catalogRevision = query.value(7).toLongLong();
        root.protocolVersion = query.value(8).toInt();
        result.append(root);
    }
    return result;
}

QList<LibraryTrack> LibraryCore::tracks(
    LibraryView view,
    QString* errorMessage) const
{
    QList<LibraryTrack> result;
    if (!m_ready)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 未就绪");
        }
        return result;
    }

    auto connection = openDatabase(m_databasePath, true, errorMessage);
    if (!connection)
    {
        return result;
    }

    QString sql;
    if (view == LibraryView::Recent)
    {
        sql = QStringLiteral(
            "SELECT a.asset_id, COALESCE(e.entry_id,''), COALESCE(a.legacy_id,''), "
            "h.snapshot_title, h.snapshot_artist, h.snapshot_album, h.duration_ms, "
            "h.snapshot_cover_url, h.snapshot_lyric_url, a.quality, h.snapshot_source_url, "
            "COALESCE(e.state,'offline'), EXISTS(SELECT 1 FROM favorites f WHERE f.asset_id=a.asset_id), "
            "h.played_at, COALESCE(e.download_url,''), e.file_size, COALESCE(e.content_type,''), "
            "COALESCE(e.accepts_ranges,0), COALESCE(e.etag,''), COALESCE(e.last_modified,''), "
            "a.version_tag, COALESCE(a.full_content_hash,''), COALESCE(r.server_id,''), "
            "EXISTS(SELECT 1 FROM library_entries s WHERE s.asset_id=a.asset_id AND s.source_kind='local' AND s.state='available'), "
            "EXISTS(SELECT 1 FROM library_entries s WHERE s.asset_id=a.asset_id AND s.source_kind='remote' AND s.state<>'removed'), "
            "EXISTS(SELECT 1 FROM library_entries s WHERE s.asset_id=a.asset_id AND s.source_kind='local' AND s.state='available'), "
            "COALESCE((SELECT f.sync_state FROM favorites f WHERE f.asset_id=a.asset_id),'local_only') "
            "FROM playback_history h JOIN media_assets a ON a.asset_id=h.asset_id "
            "LEFT JOIN library_entries e ON e.entry_id=h.entry_id AND e.asset_id=h.asset_id "
            "LEFT JOIN library_roots r ON r.root_id=e.root_id "
            "ORDER BY h.played_at DESC, h.history_id DESC LIMIT 500");
    }
    else
    {
        sql = QStringLiteral(
            "SELECT a.asset_id, e.entry_id, COALESCE(a.legacy_id,''), a.title, a.artist, a.album, "
            "a.duration_ms, a.cover_url, a.lyric_url, a.quality, e.source_url, e.state, "
            "EXISTS(SELECT 1 FROM favorites f WHERE f.asset_id=a.asset_id), '', "
            "COALESCE(e.download_url,''), e.file_size, COALESCE(e.content_type,''), "
            "e.accepts_ranges, COALESCE(e.etag,''), COALESCE(e.last_modified,''), "
            "a.version_tag, COALESCE(a.full_content_hash,''), COALESCE(r.server_id,''), "
            "EXISTS(SELECT 1 FROM library_entries s WHERE s.asset_id=a.asset_id AND s.source_kind='local' AND s.state='available'), "
            "EXISTS(SELECT 1 FROM library_entries s WHERE s.asset_id=a.asset_id AND s.source_kind='remote' AND s.state<>'removed'), "
            "EXISTS(SELECT 1 FROM library_entries s WHERE s.asset_id=a.asset_id AND s.source_kind='local' AND s.state='available'), "
            "COALESCE((SELECT f.sync_state FROM favorites f WHERE f.asset_id=a.asset_id),'local_only') "
            "FROM library_entries e JOIN media_assets a ON a.asset_id=e.asset_id "
            "LEFT JOIN library_roots r ON r.root_id=e.root_id ");
        if (view == LibraryView::Local)
        {
            sql += QStringLiteral(
                "WHERE e.source_kind='local' AND e.state='available' "
                "ORDER BY a.title COLLATE NOCASE, a.artist COLLATE NOCASE");
        }
        else if (view == LibraryView::Remote)
        {
            sql += QStringLiteral(
                "WHERE e.source_kind='remote' AND e.state<>'removed' "
                "ORDER BY e.state='available' DESC, a.title COLLATE NOCASE, "
                "a.artist COLLATE NOCASE");
        }
        else
        {
            sql += QStringLiteral(
                "WHERE EXISTS(SELECT 1 FROM favorites f WHERE f.asset_id=a.asset_id) "
                "AND NOT EXISTS(SELECT 1 FROM local_visibility_overrides v "
                "WHERE v.entity_type='favorite' AND v.entity_id=a.asset_id AND v.visible=0) "
                "ORDER BY e.source_kind='local' DESC,e.state='available' DESC,a.title COLLATE NOCASE");
        }
    }

    QSqlQuery query(connection->database());
    if (!query.exec(sql))
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return result;
    }

    QSet<QString> emittedAssets;
    while (query.next())
    {
        LibraryTrack track = trackFromQuery(query);
        if (view != LibraryView::Local && emittedAssets.contains(track.assetId))
        {
            continue;
        }
        emittedAssets.insert(track.assetId);
        result.append(track);
    }
    if (view != LibraryView::Recent)
    {
        QCollator collator;
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        collator.setNumericMode(true);
        std::stable_sort(result.begin(), result.end(),
                         [&collator, view](const LibraryTrack& left,
                                           const LibraryTrack& right) {
            if (view == LibraryView::Remote
                && left.available != right.available)
            {
                return left.available;
            }
            if (view == LibraryView::Favorites)
            {
                const bool leftLocal = left.sourceUrl.isLocalFile();
                const bool rightLocal = right.sourceUrl.isLocalFile();
                if (leftLocal != rightLocal)
                {
                    return leftLocal;
                }
                if (left.available != right.available)
                {
                    return left.available;
                }
            }
            const QString leftKey = left.sourceUrl.isLocalFile()
                ? QFileInfo(left.sourceUrl.toLocalFile()).completeBaseName()
                : left.title;
            const QString rightKey = right.sourceUrl.isLocalFile()
                ? QFileInfo(right.sourceUrl.toLocalFile()).completeBaseName()
                : right.title;
            const int titleOrder = collator.compare(leftKey, rightKey);
            if (titleOrder != 0)
            {
                return titleOrder < 0;
            }
            const int artistOrder = collator.compare(left.artist, right.artist);
            if (artistOrder != 0)
            {
                return artistOrder < 0;
            }
            return left.entryId < right.entryId;
        });
    }
    return result;
}

bool LibraryCore::applyRemoteSnapshot(
    const RemoteCatalogSnapshot& snapshot,
    QString* errorMessage) const
{
    if (!m_ready || m_readOnly)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 不可写");
        }
        return false;
    }
    if (!validateRemoteIdentity(snapshot.serverId,
                                snapshot.protocolVersion,
                                snapshot.revision,
                                errorMessage))
    {
        return false;
    }
    QSet<QString> mediaIds;
    for (const RemoteCatalogEntry& entry : snapshot.entries)
    {
        if (!entry.isValid() || mediaIds.contains(entry.mediaId))
        {
            if (errorMessage)
            {
                *errorMessage = entry.isValid()
                    ? QStringLiteral("远端快照包含重复媒体 ID: %1").arg(entry.mediaId)
                    : QStringLiteral("远端快照包含无效媒体条目");
            }
            return false;
        }
        mediaIds.insert(entry.mediaId);
    }

    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlDatabase& database = connection->database();
    if (!database.transaction())
    {
        if (errorMessage)
        {
            *errorMessage = database.lastError().text();
        }
        return false;
    }
    if (!ensureRemoteRoot(database, snapshot.serverId,
                          snapshot.protocolVersion, errorMessage))
    {
        database.rollback();
        return false;
    }

    QSqlQuery stored(database);
    stored.prepare(QStringLiteral(
        "SELECT catalog_revision FROM library_roots WHERE server_id=?"));
    stored.addBindValue(snapshot.serverId);
    if (!stored.exec() || !stored.next())
    {
        if (errorMessage)
        {
            *errorMessage = stored.lastError().text();
        }
        database.rollback();
        return false;
    }
    if (snapshot.revision < stored.value(0).toLongLong())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端快照 revision 发生倒退");
        }
        database.rollback();
        return false;
    }

    QSqlQuery unseen(database);
    unseen.prepare(QStringLiteral(
        "UPDATE library_entries SET state='unseen',updated_at=? "
        "WHERE root_id=? AND state<>'removed'"));
    unseen.addBindValue(nowUtc());
    unseen.addBindValue(remoteRootId(snapshot.serverId));
    if (!unseen.exec())
    {
        if (errorMessage)
        {
            *errorMessage = unseen.lastError().text();
        }
        database.rollback();
        return false;
    }

    for (const RemoteCatalogEntry& entry : snapshot.entries)
    {
        if (!upsertRemoteEntry(database, snapshot.serverId, entry, errorMessage))
        {
            database.rollback();
            return false;
        }
    }

    QSqlQuery removed(database);
    removed.prepare(QStringLiteral(
        "UPDATE library_entries SET state='removed',updated_at=? "
        "WHERE root_id=? AND state='unseen'"));
    removed.addBindValue(nowUtc());
    removed.addBindValue(remoteRootId(snapshot.serverId));
    if (!removed.exec()
        || !advanceRemoteRevision(database, snapshot.serverId,
                                  snapshot.revision, errorMessage))
    {
        if (errorMessage && errorMessage->isEmpty())
        {
            *errorMessage = removed.lastError().text();
        }
        database.rollback();
        return false;
    }
    if (!database.commit())
    {
        if (errorMessage)
        {
            *errorMessage = database.lastError().text();
        }
        return false;
    }
    return true;
}

bool LibraryCore::applyRemoteRevision(
    const RemoteCatalogRevision& revision,
    QString* errorMessage) const
{
    if (!m_ready || m_readOnly)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 不可写");
        }
        return false;
    }
    if (!validateRemoteIdentity(revision.serverId,
                                revision.protocolVersion,
                                revision.targetRevision,
                                errorMessage)
        || revision.baseRevision < 0
        || revision.targetRevision < revision.baseRevision)
    {
        if (errorMessage && errorMessage->isEmpty())
        {
            *errorMessage = QStringLiteral("远端增量 revision 范围无效");
        }
        return false;
    }
    for (const RemoteCatalogChange& change : revision.changes)
    {
        if (!change.isValid())
        {
            if (errorMessage)
            {
                *errorMessage = QStringLiteral("远端增量包含无效变更");
            }
            return false;
        }
    }
    if (revision.targetRevision == revision.baseRevision
        && !revision.changes.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("无 revision 推进时不能包含变更");
        }
        return false;
    }

    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlDatabase& database = connection->database();
    if (!database.transaction())
    {
        if (errorMessage)
        {
            *errorMessage = database.lastError().text();
        }
        return false;
    }
    if (!ensureRemoteRoot(database, revision.serverId,
                          revision.protocolVersion, errorMessage))
    {
        database.rollback();
        return false;
    }

    QSqlQuery stored(database);
    stored.prepare(QStringLiteral(
        "SELECT catalog_revision FROM library_roots WHERE server_id=?"));
    stored.addBindValue(revision.serverId);
    if (!stored.exec() || !stored.next())
    {
        if (errorMessage)
        {
            *errorMessage = stored.lastError().text();
        }
        database.rollback();
        return false;
    }
    const qint64 currentRevision = stored.value(0).toLongLong();
    if (currentRevision != revision.baseRevision)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral(
                "远端增量基线不匹配: 本地 %1，收到 %2")
                .arg(currentRevision)
                .arg(revision.baseRevision);
        }
        database.rollback();
        return false;
    }

    for (const RemoteCatalogChange& change : revision.changes)
    {
        const bool applied = change.kind == RemoteCatalogChangeKind::Remove
            ? tombstoneRemoteEntry(database, revision.serverId,
                                   change.mediaId, errorMessage)
            : upsertRemoteEntry(database, revision.serverId,
                                change.entry, errorMessage);
        if (!applied)
        {
            database.rollback();
            return false;
        }
    }
    if (!advanceRemoteRevision(database, revision.serverId,
                               revision.targetRevision, errorMessage))
    {
        database.rollback();
        return false;
    }
    if (!database.commit())
    {
        if (errorMessage)
        {
            *errorMessage = database.lastError().text();
        }
        return false;
    }
    return true;
}

bool LibraryCore::markRemoteServerOffline(
    const QString& serverId,
    QString* errorMessage) const
{
    if (!m_ready || m_readOnly || serverId.trimmed().isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 不可写或服务器 ID 无效");
        }
        return false;
    }
    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlDatabase& database = connection->database();
    if (!database.transaction())
    {
        if (errorMessage)
        {
            *errorMessage = database.lastError().text();
        }
        return false;
    }
    QSqlQuery root(database);
    root.prepare(QStringLiteral(
        "UPDATE library_roots SET state='offline',updated_at=? WHERE server_id=?"));
    root.addBindValue(nowUtc());
    root.addBindValue(serverId);
    if (!root.exec() || root.numRowsAffected() != 1)
    {
        if (errorMessage)
        {
            *errorMessage = root.lastError().text().isEmpty()
                ? QStringLiteral("远端服务器尚未投影")
                : root.lastError().text();
        }
        database.rollback();
        return false;
    }
    QSqlQuery entries(database);
    entries.prepare(QStringLiteral(
        "UPDATE library_entries SET state='offline',updated_at=? "
        "WHERE root_id=? AND state='available'"));
    entries.addBindValue(nowUtc());
    entries.addBindValue(remoteRootId(serverId));
    if (!entries.exec())
    {
        if (errorMessage)
        {
            *errorMessage = entries.lastError().text();
        }
        database.rollback();
        return false;
    }
    if (!database.commit())
    {
        if (errorMessage)
        {
            *errorMessage = database.lastError().text();
        }
        return false;
    }
    return true;
}

qint64 LibraryCore::remoteCatalogRevision(
    const QString& serverId,
    QString* errorMessage) const
{
    if (!m_ready || serverId.trimmed().isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 未就绪或服务器 ID 无效");
        }
        return -1;
    }
    auto connection = openDatabase(m_databasePath, true, errorMessage);
    if (!connection)
    {
        return -1;
    }
    QSqlQuery query(connection->database());
    query.prepare(QStringLiteral(
        "SELECT catalog_revision FROM library_roots WHERE server_id=?"));
    query.addBindValue(serverId);
    if (!query.exec())
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return -1;
    }
    return query.next() ? query.value(0).toLongLong() : 0;
}

LibraryReconcileResult LibraryCore::reconcileRoot(
    const QString& rootId,
    const std::function<bool()>& cancelled) const
{
    LibraryReconcileResult result;
    result.rootId = rootId;
    if (!m_ready || m_readOnly)
    {
        result.errors.append(QStringLiteral("LibraryCore 不可写"));
        return result;
    }

    QString error;
    auto connection = openDatabase(m_databasePath, false, &error);
    if (!connection)
    {
        result.errors.append(error);
        return result;
    }
    QSqlDatabase& database = connection->database();
    QSqlQuery rootQuery(database);
    rootQuery.prepare(QStringLiteral(
        "SELECT path, recursive FROM library_roots WHERE root_id=?"));
    rootQuery.addBindValue(rootId);
    if (!rootQuery.exec() || !rootQuery.next())
    {
        result.errors.append(rootQuery.lastError().text().isEmpty()
                                 ? QStringLiteral("资料库根目录不存在")
                                 : rootQuery.lastError().text());
        return result;
    }
    const QString rootPath = rootQuery.value(0).toString();
    const bool recursive = rootQuery.value(1).toBool();

    const QFileInfo rootInfo(rootPath);
    if (!rootInfo.isDir())
    {
        if (!database.transaction())
        {
            result.errors.append(database.lastError().text());
            return result;
        }
        QSqlQuery updateEntries(database);
        updateEntries.prepare(QStringLiteral(
            "UPDATE library_entries SET state='offline', updated_at=? "
            "WHERE root_id=? AND state!='offline'"));
        updateEntries.addBindValue(nowUtc());
        updateEntries.addBindValue(rootId);
        if (!updateEntries.exec())
        {
            database.rollback();
            result.errors.append(updateEntries.lastError().text());
            return result;
        }
        result.offline = updateEntries.numRowsAffected();
        QSqlQuery updateRoot(database);
        updateRoot.prepare(QStringLiteral(
            "UPDATE library_roots SET state='offline', updated_at=? WHERE root_id=?"));
        updateRoot.addBindValue(nowUtc());
        updateRoot.addBindValue(rootId);
        if (!updateRoot.exec() || !database.commit())
        {
            database.rollback();
            result.errors.append(updateRoot.lastError().text());
        }
        return result;
    }
    if (!rootInfo.isReadable())
    {
        result.errors.append(QStringLiteral("资料库根目录不可读: %1").arg(rootPath));
        return result;
    }

    struct Discovered
    {
        QString path;
        QString relativePath;
        QString fingerprint;
        QString contentHash;
        QString title;
        QString artist;
        QString album;
        qint64 size = 0;
        qint64 modifiedMs = 0;
        bool titleAuthoritative = false;
        bool artistAuthoritative = false;
        bool albumAuthoritative = false;
        bool durationAuthoritative = false;
        qint64 durationMs = 0;
    };
    QList<Discovered> files;
    QDirIterator iterator(
        rootPath,
        QDir::Files | QDir::NoDotAndDotDot,
        recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (iterator.hasNext())
    {
        if (cancelled && cancelled())
        {
            result.cancelled = true;
            return result;
        }
        const QString path = iterator.next();
        if (!isSupportedAudioFile(path))
        {
            continue;
        }
        const QFileInfo info(path);
        const QString normalizedFilePath = normalizedPath(path);
        const QString relativePath = relativePathForRoot(normalizedFilePath, rootPath);
        QString fingerprintError;
        const QString fingerprint = sampledFingerprint(path, &fingerprintError);
        if (fingerprint.isEmpty())
        {
            result.errors.append(QStringLiteral("%1: %2").arg(path, fingerprintError));
            continue;
        }
        QString contentHash;
        QSqlQuery cachedHash(database);
        cachedHash.prepare(QStringLiteral(
            "SELECT a.full_content_hash FROM library_entries e "
            "JOIN media_assets a ON a.asset_id=e.asset_id "
            "WHERE e.root_id=? AND e.relative_path=? AND e.file_size=? "
            "AND e.modified_ms=? AND e.observed_fingerprint=? LIMIT 1"));
        cachedHash.addBindValue(rootId);
        cachedHash.addBindValue(relativePath);
        cachedHash.addBindValue(info.size());
        cachedHash.addBindValue(info.lastModified().toMSecsSinceEpoch());
        cachedHash.addBindValue(fingerprint);
        if (!cachedHash.exec())
        {
            result.errors.append(cachedHash.lastError().text());
            continue;
        }
        if (cachedHash.next())
        {
            contentHash = cachedHash.value(0).toString();
        }
        if (contentHash.isEmpty())
        {
            contentHash = fullContentHash(path, &fingerprintError);
            if (contentHash.isEmpty())
            {
                result.errors.append(QStringLiteral("%1: %2").arg(path, fingerprintError));
                continue;
            }
        }
        Discovered file;
        file.path = normalizedFilePath;
        file.relativePath = relativePath;
        file.fingerprint = fingerprint;
        file.contentHash = contentHash;
        file.size = info.size();
        file.modifiedMs = info.lastModified().toMSecsSinceEpoch();
        metadataFromFileName(path, &file.title, &file.artist, &file.album);
        if (m_metadataReader)
        {
            const LibraryMediaMetadata metadata = m_metadataReader(
                QUrl::fromLocalFile(normalizedFilePath));
            if (!metadata.title.trimmed().isEmpty())
            {
                file.title = metadata.title.trimmed();
                file.titleAuthoritative = true;
            }
            if (!metadata.artist.trimmed().isEmpty())
            {
                file.artist = metadata.artist.trimmed();
                file.artistAuthoritative = true;
            }
            if (!metadata.album.trimmed().isEmpty())
            {
                file.album = metadata.album.trimmed();
                file.albumAuthoritative = true;
            }
            if (metadata.durationMs > 0)
            {
                file.durationMs = metadata.durationMs;
                file.durationAuthoritative = true;
            }
        }
        files.append(file);
    }
    result.discovered = files.size();
    if (!result.errors.isEmpty())
    {
        return result;
    }

    if (!database.transaction())
    {
        result.errors.append(database.lastError().text());
        return result;
    }
    QSqlQuery markUnseen(database);
    markUnseen.prepare(QStringLiteral(
        "UPDATE library_entries SET state='unseen' "
        "WHERE root_id=? AND state!='ignored'"));
    markUnseen.addBindValue(rootId);
    if (!markUnseen.exec())
    {
        database.rollback();
        result.errors.append(markUnseen.lastError().text());
        return result;
    }

    for (const Discovered& file : files)
    {
        if (cancelled && cancelled())
        {
            database.rollback();
            result.cancelled = true;
            return result;
        }

        QSqlQuery ignored(database);
        ignored.prepare(QStringLiteral(
            "SELECT observed_fingerprint FROM ignored_entries WHERE root_id=? AND relative_path=?"));
        ignored.addBindValue(rootId);
        ignored.addBindValue(file.relativePath);
        if (!ignored.exec())
        {
            database.rollback();
            result.errors.append(ignored.lastError().text());
            return result;
        }
        if (ignored.next())
        {
            if (ignored.value(0).toString() == file.fingerprint)
            {
                ++result.ignored;
                continue;
            }
            QSqlQuery clearIgnored(database);
            clearIgnored.prepare(QStringLiteral(
                "DELETE FROM ignored_entries WHERE root_id=? AND relative_path=?"));
            clearIgnored.addBindValue(rootId);
            clearIgnored.addBindValue(file.relativePath);
            if (!clearIgnored.exec())
            {
                database.rollback();
                result.errors.append(clearIgnored.lastError().text());
                return result;
            }
        }

        EntryInput input;
        input.rootId = rootId;
        input.relativePath = file.relativePath;
        input.sourceUrl = QUrl::fromLocalFile(file.path).toString(QUrl::FullyEncoded);
        input.fingerprint = file.fingerprint;
        input.fullContentHash = file.contentHash;
        input.title = file.title;
        input.artist = file.artist;
        input.album = file.album;
        input.durationMs = file.durationMs;
        input.fileSize = file.size;
        input.modifiedMs = file.modifiedMs;
        input.titleAuthoritative = file.titleAuthoritative;
        input.artistAuthoritative = file.artistAuthoritative;
        input.albumAuthoritative = file.albumAuthoritative;
        input.durationAuthoritative = file.durationAuthoritative;
        input.available = true;
        QString entryId;
        if (!upsertEntry(database, input, &result, &entryId, &error))
        {
            database.rollback();
            result.errors.append(error);
            return result;
        }
    }

    QSqlQuery markOffline(database);
    markOffline.prepare(QStringLiteral(
        "UPDATE library_entries SET state='offline', updated_at=? "
        "WHERE root_id=? AND state='unseen'"));
    markOffline.addBindValue(nowUtc());
    markOffline.addBindValue(rootId);
    if (!markOffline.exec())
    {
        database.rollback();
        result.errors.append(markOffline.lastError().text());
        return result;
    }
    result.offline = markOffline.numRowsAffected();

    QSqlQuery updateRoot(database);
    updateRoot.prepare(QStringLiteral(
        "UPDATE library_roots SET state='available', last_scanned_at=?, updated_at=? WHERE root_id=?"));
    const QString scanTime = nowUtc();
    updateRoot.addBindValue(scanTime);
    updateRoot.addBindValue(scanTime);
    updateRoot.addBindValue(rootId);
    if (!updateRoot.exec() || !database.commit())
    {
        database.rollback();
        result.errors.append(updateRoot.lastError().text().isEmpty()
                                 ? database.lastError().text()
                                 : updateRoot.lastError().text());
    }
    return result;
}

bool LibraryCore::setFavorite(
    const QString& assetId,
    bool liked,
    QString* errorMessage) const
{
    if (!m_ready || m_readOnly || assetId.trimmed().isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 不可写或资产标识为空");
        }
        return false;
    }
    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlQuery query(connection->database());
    if (liked)
    {
        query.prepare(QStringLiteral(
            "INSERT INTO favorites(asset_id, created_at) VALUES(?, ?) "
            "ON CONFLICT(asset_id) DO NOTHING"));
        query.addBindValue(assetId.trimmed());
        query.addBindValue(nowUtc());
    }
    else
    {
        query.prepare(QStringLiteral("DELETE FROM favorites WHERE asset_id=?"));
        query.addBindValue(assetId.trimmed());
    }
    if (!query.exec())
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    return true;
}

bool LibraryCore::recordPlayback(
    const LibraryPlaybackRecord& record,
    QString* errorMessage) const
{
    if (!m_ready || m_readOnly || record.assetId.trimmed().isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 不可写或资产标识为空");
        }
        return false;
    }
    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlDatabase& database = connection->database();
    if (!database.transaction())
    {
        if (errorMessage)
        {
            *errorMessage = database.lastError().text();
        }
        return false;
    }
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO playback_history(asset_id, entry_id, played_at, position_ms, "
        "snapshot_title, snapshot_artist, snapshot_album, snapshot_source_url, "
        "snapshot_cover_url, snapshot_lyric_url, duration_ms) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    query.addBindValue(record.assetId.trimmed());
    query.addBindValue(record.entryId.isEmpty() ? QVariant() : QVariant(record.entryId));
    query.addBindValue(nowUtc());
    query.addBindValue(record.positionMs);
    query.addBindValue(record.title);
    query.addBindValue(record.artist);
    query.addBindValue(record.album);
    query.addBindValue(record.sourceUrl.toString(QUrl::FullyEncoded));
    query.addBindValue(record.coverUrl);
    query.addBindValue(record.lyricUrl);
    query.addBindValue(record.durationMs);
    if (!query.exec())
    {
        database.rollback();
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    QSqlQuery trim(database);
    trim.prepare(QStringLiteral(
        "DELETE FROM playback_history WHERE history_id NOT IN "
        "(SELECT history_id FROM playback_history "
        "ORDER BY played_at DESC, history_id DESC LIMIT ?)"));
    trim.addBindValue(kHistoryLimit);
    if (!trim.exec() || !database.commit())
    {
        database.rollback();
        if (errorMessage)
        {
            *errorMessage = trim.lastError().text().isEmpty()
                ? database.lastError().text() : trim.lastError().text();
        }
        return false;
    }
    return true;
}

bool LibraryCore::ignoreEntry(
    const QString& entryId,
    QString* errorMessage) const
{
    if (!m_ready || m_readOnly || entryId.trimmed().isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 不可写或入口标识为空");
        }
        return false;
    }
    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlDatabase& database = connection->database();
    if (!database.transaction())
    {
        return false;
    }
    QSqlQuery read(database);
    read.prepare(QStringLiteral(
        "SELECT root_id, relative_path, observed_fingerprint FROM library_entries WHERE entry_id=?"));
    read.addBindValue(entryId.trimmed());
    if (!read.exec() || !read.next())
    {
        database.rollback();
        if (errorMessage)
        {
            *errorMessage = read.lastError().text().isEmpty()
                ? QStringLiteral("入口不存在") : read.lastError().text();
        }
        return false;
    }
    QSqlQuery ignored(database);
    ignored.prepare(QStringLiteral(
        "INSERT INTO ignored_entries(root_id, relative_path, observed_fingerprint, ignored_at) "
        "VALUES(?, ?, ?, ?) ON CONFLICT(root_id, relative_path) DO UPDATE SET "
        "observed_fingerprint=excluded.observed_fingerprint, ignored_at=excluded.ignored_at"));
    ignored.addBindValue(read.value(0));
    ignored.addBindValue(read.value(1));
    ignored.addBindValue(read.value(2));
    ignored.addBindValue(nowUtc());
    if (!ignored.exec())
    {
        database.rollback();
        if (errorMessage)
        {
            *errorMessage = ignored.lastError().text();
        }
        return false;
    }
    QSqlQuery hide(database);
    hide.prepare(QStringLiteral(
        "UPDATE library_entries SET state='ignored', updated_at=? WHERE entry_id=?"));
    hide.addBindValue(nowUtc());
    hide.addBindValue(entryId.trimmed());
    if (!hide.exec() || !database.commit())
    {
        database.rollback();
        if (errorMessage)
        {
            *errorMessage = hide.lastError().text().isEmpty()
                ? database.lastError().text() : hide.lastError().text();
        }
        return false;
    }
    return true;
}

QList<LibraryPlaylist> LibraryCore::playlists(QString* errorMessage) const
{
    QList<LibraryPlaylist> result;
    if (!m_ready)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 未就绪");
        }
        return result;
    }
    auto connection = openDatabase(m_databasePath, true, errorMessage);
    if (!connection)
    {
        return result;
    }
    QSqlQuery query(connection->database());
    if (!query.exec(QStringLiteral(
            "SELECT playlist_id,name,description,cover_path,created_at,updated_at "
            "FROM playlists ORDER BY updated_at DESC,playlist_id DESC")))
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return result;
    }
    while (query.next())
    {
        result.append(LibraryPlaylist{
            query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString(), query.value(5).toString()});
    }
    return result;
}

QList<LibraryPlaylistItem> LibraryCore::playlistItems(
    const QString& playlistId,
    QString* errorMessage) const
{
    QList<LibraryPlaylistItem> result;
    if (!m_ready || playlistId.trimmed().isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 未就绪或歌单标识为空");
        }
        return result;
    }
    auto connection = openDatabase(m_databasePath, true, errorMessage);
    if (!connection)
    {
        return result;
    }
    QSqlQuery query(connection->database());
    query.prepare(QStringLiteral(
        "SELECT pi.item_id,pi.playlist_id,COALESCE(pi.entry_id,''),pi.asset_id,"
        "COALESCE(a.title,pi.snapshot_title),COALESCE(a.artist,pi.snapshot_artist),"
        "COALESCE(a.album,pi.snapshot_album),COALESCE(e.source_url,pi.snapshot_source_url),"
        "COALESCE(a.cover_url,''),COALESCE(a.lyric_url,''),COALESCE(e.download_url,''),"
        "COALESCE(a.quality,''),COALESCE(r.server_id,''),COALESCE(a.duration_ms,0),"
        "pi.position,pi.added_at "
        "FROM playlist_items pi "
        "LEFT JOIN media_assets a ON a.asset_id=pi.asset_id "
        "LEFT JOIN library_entries e ON e.entry_id=pi.entry_id AND e.asset_id=pi.asset_id "
        "LEFT JOIN library_roots r ON r.root_id=e.root_id "
        "WHERE pi.playlist_id=? ORDER BY pi.position,pi.item_id"));
    query.addBindValue(playlistId.trimmed());
    if (!query.exec())
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return result;
    }
    while (query.next())
    {
        result.append(LibraryPlaylistItem{
            query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toString(), query.value(5).toString(),
            query.value(6).toString(), query.value(7).toString(),
            query.value(8).toString(), query.value(9).toString(),
            query.value(10).toString(), query.value(11).toString(),
            query.value(12).toString(), query.value(13).toLongLong(),
            query.value(14).toInt(), query.value(15).toString()});
    }
    return result;
}

bool LibraryCore::createPlaylist(const QString& name,
                                 const QString& description,
                                 const QString& coverPath,
                                 QString* playlistId,
                                 QString* errorMessage) const
{
    if (!m_ready || m_readOnly || name.trimmed().isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LibraryCore 不可写或歌单名称为空");
        }
        return false;
    }
    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlQuery next(connection->database());
    if (!next.exec(QStringLiteral(
            "SELECT COALESCE(MAX(CAST(playlist_id AS INTEGER)),0)+1 FROM playlists"))
        || !next.next())
    {
        if (errorMessage)
        {
            *errorMessage = next.lastError().text();
        }
        return false;
    }
    const QString id = QString::number(next.value(0).toLongLong());
    const QString timestamp = nowUtc();
    QSqlQuery insert(connection->database());
    insert.prepare(QStringLiteral(
        "INSERT INTO playlists(playlist_id,name,description,cover_path,created_at,updated_at) "
        "VALUES(?,?,?,?,?,?)"));
    insert.addBindValue(id);
    insert.addBindValue(name.trimmed());
    insert.addBindValue(description.trimmed());
    insert.addBindValue(coverPath.trimmed());
    insert.addBindValue(timestamp);
    insert.addBindValue(timestamp);
    if (!insert.exec())
    {
        if (errorMessage)
        {
            *errorMessage = insert.lastError().text();
        }
        return false;
    }
    if (playlistId)
    {
        *playlistId = id;
    }
    return true;
}

namespace
{
bool updatePlaylistField(const QString& databasePath,
                         const QString& playlistId,
                         const QString& field,
                         const QString& value,
                         QString* errorMessage)
{
    auto connection = openDatabase(databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlQuery query(connection->database());
    query.prepare(QStringLiteral("UPDATE playlists SET %1=?,updated_at=? WHERE playlist_id=?")
                      .arg(field));
    query.addBindValue(value.trimmed());
    query.addBindValue(nowUtc());
    query.addBindValue(playlistId.trimmed());
    if (!query.exec() || query.numRowsAffected() <= 0)
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text().isEmpty()
                ? QStringLiteral("歌单不存在") : query.lastError().text();
        }
        return false;
    }
    return true;
}
}

bool LibraryCore::renamePlaylist(const QString& playlistId,
                                 const QString& name,
                                 QString* errorMessage) const
{
    return m_ready && !m_readOnly && !name.trimmed().isEmpty()
        && updatePlaylistField(m_databasePath, playlistId, QStringLiteral("name"), name, errorMessage);
}

bool LibraryCore::updatePlaylistDescription(const QString& playlistId,
                                            const QString& description,
                                            QString* errorMessage) const
{
    return m_ready && !m_readOnly
        && updatePlaylistField(m_databasePath, playlistId, QStringLiteral("description"), description, errorMessage);
}

bool LibraryCore::updatePlaylistCover(const QString& playlistId,
                                      const QString& coverPath,
                                      QString* errorMessage) const
{
    return m_ready && !m_readOnly
        && updatePlaylistField(m_databasePath, playlistId, QStringLiteral("cover_path"), coverPath, errorMessage);
}

bool LibraryCore::deletePlaylist(const QString& playlistId, QString* errorMessage) const
{
    if (!m_ready || m_readOnly)
    {
        return false;
    }
    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlQuery query(connection->database());
    query.prepare(QStringLiteral("DELETE FROM playlists WHERE playlist_id=?"));
    query.addBindValue(playlistId.trimmed());
    if (!query.exec())
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    return query.numRowsAffected() > 0;
}

bool LibraryCore::addPlaylistItem(const QString& playlistId,
                                  const LibraryPlaylistItem& item,
                                  QString* errorMessage) const
{
    if (!m_ready || m_readOnly || playlistId.trimmed().isEmpty())
    {
        return false;
    }
    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlDatabase& database = connection->database();
    QString assetId = item.assetId.trimmed();
    QString entryId = item.entryId.trimmed();
    QSqlQuery resolve(database);
    resolve.prepare(QStringLiteral(
        "SELECT a.asset_id,e.entry_id FROM media_assets a JOIN library_entries e ON e.asset_id=a.asset_id "
        "WHERE a.asset_id=? OR a.legacy_id=? OR e.source_url=? LIMIT 1"));
    resolve.addBindValue(assetId);
    resolve.addBindValue(assetId);
    resolve.addBindValue(QUrl(item.sourceUrl).toString(QUrl::FullyEncoded));
    if (resolve.exec() && resolve.next())
    {
        assetId = resolve.value(0).toString();
        entryId = resolve.value(1).toString();
    }
    if (assetId.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("歌单歌曲尚未进入 LibraryCore");
        }
        return false;
    }
    QSqlQuery duplicate(database);
    duplicate.prepare(QStringLiteral(
        "SELECT 1 FROM playlist_items WHERE playlist_id=? AND asset_id=? LIMIT 1"));
    duplicate.addBindValue(playlistId.trimmed());
    duplicate.addBindValue(assetId);
    if (duplicate.exec() && duplicate.next())
    {
        return true;
    }
    QSqlQuery next(database);
    next.prepare(QStringLiteral(
        "SELECT COALESCE(MAX(position),0)+1 FROM playlist_items WHERE playlist_id=?"));
    next.addBindValue(playlistId.trimmed());
    if (!next.exec() || !next.next())
    {
        return false;
    }
    const int position = next.value(0).toInt();
    QSqlQuery insert(database);
    insert.prepare(QStringLiteral(
        "INSERT INTO playlist_items(item_id,playlist_id,entry_id,asset_id,position,snapshot_title,"
        "snapshot_artist,snapshot_album,snapshot_source_url,added_at) VALUES(?,?,?,?,?,?,?,?,?,?)"));
    insert.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
    insert.addBindValue(playlistId.trimmed());
    insert.addBindValue(entryId.isEmpty() ? QVariant() : QVariant(entryId));
    insert.addBindValue(assetId);
    insert.addBindValue(position);
    insert.addBindValue(item.title);
    insert.addBindValue(item.artist);
    insert.addBindValue(item.album);
    insert.addBindValue(item.sourceUrl);
    insert.addBindValue(nowUtc());
    if (!insert.exec())
    {
        if (errorMessage)
        {
            *errorMessage = insert.lastError().text();
        }
        return false;
    }
    return true;
}

bool LibraryCore::removePlaylistItem(const QString& playlistId,
                                     const QString& assetOrLegacyId,
                                     QString* errorMessage) const
{
    if (!m_ready || m_readOnly)
    {
        return false;
    }
    auto connection = openDatabase(m_databasePath, false, errorMessage);
    if (!connection)
    {
        return false;
    }
    QSqlQuery query(connection->database());
    query.prepare(QStringLiteral(
        "DELETE FROM playlist_items WHERE playlist_id=? AND asset_id IN "
        "(SELECT asset_id FROM media_assets WHERE asset_id=? OR legacy_id=?)"));
    query.addBindValue(playlistId.trimmed());
    query.addBindValue(assetOrLegacyId.trimmed());
    query.addBindValue(assetOrLegacyId.trimmed());
    if (!query.exec())
    {
        if (errorMessage)
        {
            *errorMessage = query.lastError().text();
        }
        return false;
    }
    return query.numRowsAffected() > 0;
}

QList<LibraryRootSpec> LibraryCore::defaultRoots(
    const QString& applicationDirectory)
{
    const QString appDir = normalizedPath(applicationDirectory);
    QList<LibraryRootSpec> roots;
    QSet<QString> seen;

    const QString managedPath = normalizedPath(
        QDir(appDir).filePath(QStringLiteral("musics")));
    QDir().mkpath(managedPath);
    LibraryRootSpec managed;
    managed.path = managedPath;
    managed.kind = LibraryRootKind::Managed;
    managed.rootId = deterministicId(
        QStringLiteral("root_"), comparisonPath(managedPath).toUtf8());
    roots.append(managed);
    seen.insert(comparisonPath(managedPath));

    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("MUSIC")),
        QDir(appDir).filePath(QStringLiteral("../MUSIC")),
        QDir(appDir).filePath(QStringLiteral("../musics"))
    };
    for (const QString& candidate : candidates)
    {
        if (!QFileInfo(candidate).isDir())
        {
            continue;
        }
        const QString path = normalizedPath(candidate);
        const QString identity = comparisonPath(path);
        if (seen.contains(identity))
        {
            continue;
        }
        seen.insert(identity);
        LibraryRootSpec root;
        root.path = path;
        root.kind = LibraryRootKind::Reference;
        root.rootId = deterministicId(QStringLiteral("root_"), identity.toUtf8());
        roots.append(root);
    }
    return roots;
}
