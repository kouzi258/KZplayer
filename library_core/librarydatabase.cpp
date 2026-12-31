#include "librarydatabase_p.h"
#include "localfilescan_p.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace LibraryDb
{
using LocalFileScan::EntryInput;
using LocalFileScan::normalizedPath;

ScopedDatabase::ScopedDatabase(const QString& path, bool readOnly)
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

ScopedDatabase::~ScopedDatabase()
{
    if (m_database.isValid())
    {
        m_database.close();
    }
    m_database = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connectionName);
}

QString nowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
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

QString deterministicId(const QString& prefix, const QByteArray& value)
{
    return prefix + QString::fromLatin1(
        QCryptographicHash::hash(value, QCryptographicHash::Sha256).toHex());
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

namespace
{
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

bool upsertAsset(QSqlDatabase& database, const EntryInput& input, const QString& assetId, QString* errorMessage)
{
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
}

bool resolvePlaylistEntry(QSqlDatabase& db, const LibraryPlaylistItem& item,
                          PlaylistLookup lookup, EntryIdentity* result, QString* errorMessage)
{
    *result = {};
    const auto id = item.assetId.trimmed();
    const auto url = QDir::isAbsolutePath(item.sourceUrl)
        ? QUrl::fromLocalFile(item.sourceUrl) : QUrl(item.sourceUrl);
    const auto source = url.toString(QUrl::FullyEncoded);
    QSqlQuery query(db);
    // Preserve the selected copy. Never choose an entry from a different asset
    // just because a stale path or an old ID happens to match it.
    if (!id.isEmpty())
    {
        query.prepare(QStringLiteral(
            "SELECT a.asset_id,e.entry_id FROM media_assets a "
            "LEFT JOIN library_entries e ON e.asset_id=a.asset_id "
            "WHERE a.asset_id=? OR a.legacy_id=? "
            "ORDER BY (a.asset_id=?) DESC,(e.entry_id=?) DESC,(e.source_url=?) DESC,"
            "(e.state='available') DESC,e.entry_id,a.asset_id LIMIT 1"));
        query.addBindValue(id);
        query.addBindValue(id);
        query.addBindValue(id);
        query.addBindValue(item.entryId.trimmed());
        query.addBindValue(source);
        if (!query.exec())
        {
            if (errorMessage)
                *errorMessage = query.lastError().text();
            return false;
        }
        if (query.next())
        {
            *result = {query.value(0).toString(), query.value(1).toString()};
            return true;
        }
    }
    // Only local and legacy playlists can identify a track by URL alone.
    if (lookup == PlaylistLookup::AllowUrlFallback && !source.isEmpty())
    {
        query.prepare(QStringLiteral(
            "SELECT asset_id,entry_id FROM library_entries WHERE source_url=? "
            "ORDER BY (state='available') DESC,entry_id LIMIT 1"));
        query.addBindValue(source);
        if (!query.exec())
        {
            if (errorMessage)
                *errorMessage = query.lastError().text();
            return false;
        }
        if (query.next())
            *result = {query.value(0).toString(), query.value(1).toString()};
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

bool upsertEntry(
    QSqlDatabase& database,
    const EntryInput& input,
    LibraryReconcileResult* stats,
    EntryIdentity* identity,
    QString* errorMessage)
{
    const QString assetId = assetIdForInput(database, input, errorMessage);
    if (assetId.isEmpty() || !upsertAsset(database, input, assetId, errorMessage))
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
        if (identity)
            *identity = {assetId, entryId};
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
        if (identity)
            *identity = {assetId, entryId};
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
    if (identity)
        *identity = {assetId, entryId};
    return true;
}
}
