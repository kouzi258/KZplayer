#include "libraryusersyncstore.h"

#include <QJsonDocument>
#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

#include <utility>

namespace
{
class StoreDatabase final
{
public:
    StoreDatabase(const QString& path, QString* errorMessage)
        : m_name(QStringLiteral("QtMusicUserSync_%1")
                     .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
        , m_database(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name))
    {
        m_database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=3000"));
        m_database.setDatabaseName(path);
        if (!m_database.open() && errorMessage)
        {
            *errorMessage = m_database.lastError().text();
        }
        if (m_database.isOpen())
        {
            QSqlQuery(m_database).exec(QStringLiteral("PRAGMA foreign_keys=ON"));
        }
    }

    ~StoreDatabase()
    {
        m_database.close();
        m_database = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_name);
    }

    QSqlDatabase& get() { return m_database; }

private:
    QString m_name;
    QSqlDatabase m_database;
};

QString nowUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QString syncState(const QString& accountId)
{
    return accountId.trimmed().isEmpty()
        ? QStringLiteral("local_only")
        : QStringLiteral("pending");
}

bool setError(const QSqlQuery& query, QString* errorMessage)
{
    if (errorMessage)
    {
        *errorMessage = query.lastError().text();
    }
    return false;
}

bool enqueueOnDatabase(
    QSqlDatabase& database,
    PendingUserMutation mutation,
    QString* errorMessage)
{
    mutation.accountId = mutation.accountId.trimmed();
    if (mutation.accountId.isEmpty())
    {
        return true;
    }
    if (mutation.mutationId.isEmpty())
    {
        mutation.mutationId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    const QString timestamp = nowUtc();
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO sync_outbox(mutation_id,account_id,entity_type,entity_id,base_revision,"
        "payload_json,state,created_at,updated_at) VALUES(?,?,?,?,?,?,'pending',?,?) "
        "ON CONFLICT(account_id,entity_type,entity_id) DO UPDATE SET "
        "base_revision=excluded.base_revision,payload_json=excluded.payload_json,state='pending',"
        "attempts=0,last_error=NULL,updated_at=excluded.updated_at"));
    query.addBindValue(mutation.mutationId);
    query.addBindValue(mutation.accountId);
    query.addBindValue(mutation.entityType);
    query.addBindValue(mutation.entityId);
    query.addBindValue(mutation.baseRevision);
    query.addBindValue(QString::fromUtf8(QJsonDocument(mutation.payload).toJson(QJsonDocument::Compact)));
    query.addBindValue(timestamp);
    query.addBindValue(timestamp);
    return query.exec() || setError(query, errorMessage);
}
}

LibraryUserSyncStore::LibraryUserSyncStore(QString databasePath)
    : m_databasePath(std::move(databasePath))
{
}

bool LibraryUserSyncStore::initialize(QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlQuery query(connection.get());
    if (!query.exec(QStringLiteral(
            "SELECT version FROM library_schema WHERE singleton_id=1"))
        || !query.next() || query.value(0).toInt() < 3)
    {
        if (errorMessage && errorMessage->isEmpty())
        {
            *errorMessage = query.lastError().text().isEmpty()
                ? QStringLiteral("LibraryCore schema v3 尚未初始化")
                : query.lastError().text();
        }
        return false;
    }
    return true;
}

bool LibraryUserSyncStore::enqueue(
    const PendingUserMutation& mutation,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    return connection.get().isOpen()
        && enqueueOnDatabase(connection.get(), mutation, errorMessage);
}

QList<PendingUserMutation> LibraryUserSyncStore::pending(
    const QString& accountId,
    int limit,
    QString* errorMessage) const
{
    QList<PendingUserMutation> result;
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlQuery query(connection.get());
    query.prepare(QStringLiteral(
        "SELECT mutation_id,account_id,entity_type,entity_id,base_revision,payload_json "
        "FROM sync_outbox WHERE account_id=? AND state IN ('pending','failed') "
        "ORDER BY created_at,mutation_id LIMIT ?"));
    query.addBindValue(accountId.trimmed());
    query.addBindValue(qBound(1, limit, 1000));
    if (!query.exec())
    {
        setError(query, errorMessage);
        return result;
    }
    while (query.next())
    {
        const QJsonDocument document = QJsonDocument::fromJson(query.value(5).toByteArray());
        result.append(PendingUserMutation{
            query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toLongLong(), document.object()});
    }
    return result;
}

bool LibraryUserSyncStore::acknowledge(
    const QString& mutationId,
    qint64 revision,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.transaction())
    {
        return false;
    }
    QSqlQuery read(database);
    read.prepare(QStringLiteral("SELECT account_id FROM sync_outbox WHERE mutation_id=?"));
    read.addBindValue(mutationId);
    if (!read.exec() || !read.next())
    {
        database.rollback();
        return setError(read, errorMessage);
    }
    const QString accountId = read.value(0).toString();
    QSqlQuery remove(database);
    remove.prepare(QStringLiteral("DELETE FROM sync_outbox WHERE mutation_id=?"));
    remove.addBindValue(mutationId);
    if (!remove.exec())
    {
        database.rollback();
        return setError(remove, errorMessage);
    }
    QSqlQuery cursor(database);
    cursor.prepare(QStringLiteral(
        "INSERT INTO account_sync_state(account_id,cursor_revision,updated_at) VALUES(?,?,?) "
        "ON CONFLICT(account_id) DO UPDATE SET "
        "cursor_revision=MAX(cursor_revision,excluded.cursor_revision),updated_at=excluded.updated_at"));
    cursor.addBindValue(accountId);
    cursor.addBindValue(revision);
    cursor.addBindValue(nowUtc());
    if (!cursor.exec() || !database.commit())
    {
        database.rollback();
        return setError(cursor, errorMessage);
    }
    return true;
}

bool LibraryUserSyncStore::setFavorite(
    const QString& assetId,
    bool liked,
    const QString& accountId,
    qint64 baseRevision,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.transaction()) return false;
    QSqlQuery resolve(database);
    resolve.prepare(QStringLiteral(
        "SELECT asset_id FROM media_assets WHERE asset_id=? OR legacy_id=? LIMIT 1"));
    resolve.addBindValue(assetId);
    resolve.addBindValue(assetId);
    if (!resolve.exec() || !resolve.next())
    {
        database.rollback();
        if (errorMessage)
        {
            *errorMessage = resolve.lastError().text().isEmpty()
                ? QStringLiteral("收藏资产不存在")
                : resolve.lastError().text();
        }
        return false;
    }
    const QString resolvedAssetId = resolve.value(0).toString();
    QSqlQuery projection(database);
    if (liked)
    {
        projection.prepare(QStringLiteral(
            "INSERT INTO favorites(asset_id,created_at,account_id,sync_state,sync_revision) "
            "VALUES(?,?,?,?,?) ON CONFLICT(asset_id) DO UPDATE SET "
            "account_id=excluded.account_id,sync_state=excluded.sync_state"));
        projection.addBindValue(resolvedAssetId);
        projection.addBindValue(nowUtc());
        projection.addBindValue(accountId.trimmed());
        projection.addBindValue(syncState(accountId));
        projection.addBindValue(baseRevision);
    }
    else
    {
        projection.prepare(QStringLiteral("DELETE FROM favorites WHERE asset_id=?"));
        projection.addBindValue(resolvedAssetId);
    }
    PendingUserMutation mutation;
    mutation.accountId = accountId;
    mutation.entityType = QStringLiteral("favorite");
    mutation.entityId = resolvedAssetId;
    mutation.baseRevision = baseRevision;
    mutation.payload.insert(QStringLiteral("liked"), liked);
    if (!projection.exec()
        || !enqueueOnDatabase(database, mutation, errorMessage)
        || !database.commit())
    {
        database.rollback();
        return projection.lastError().isValid() ? setError(projection, errorMessage) : false;
    }
    return true;
}

bool LibraryUserSyncStore::createOrUpdatePlaylist(
    const LibraryPlaylist& playlist,
    const QString& accountId,
    qint64 baseRevision,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.transaction()) return false;
    const QString timestamp = nowUtc();
    QSqlQuery projection(database);
    projection.prepare(QStringLiteral(
        "INSERT INTO playlists(playlist_id,name,description,cover_path,created_at,updated_at,"
        "account_id,sync_state,sync_revision) VALUES(?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(playlist_id) DO UPDATE SET name=excluded.name,description=excluded.description,"
        "cover_path=excluded.cover_path,updated_at=excluded.updated_at,account_id=excluded.account_id,"
        "sync_state=excluded.sync_state"));
    projection.addBindValue(playlist.playlistId);
    projection.addBindValue(playlist.name);
    projection.addBindValue(playlist.description);
    projection.addBindValue(playlist.coverPath);
    projection.addBindValue(playlist.createdAt.isEmpty() ? timestamp : playlist.createdAt);
    projection.addBindValue(timestamp);
    projection.addBindValue(accountId.trimmed());
    projection.addBindValue(syncState(accountId));
    projection.addBindValue(baseRevision);
    PendingUserMutation mutation;
    mutation.accountId = accountId;
    mutation.entityType = QStringLiteral("playlist");
    mutation.entityId = playlist.playlistId;
    mutation.baseRevision = baseRevision;
    mutation.payload = {{QStringLiteral("name"), playlist.name},
                        {QStringLiteral("description"), playlist.description},
                        {QStringLiteral("cover_path"), playlist.coverPath}};
    if (!projection.exec() || !enqueueOnDatabase(database, mutation, errorMessage)
        || !database.commit())
    {
        database.rollback();
        return projection.lastError().isValid() ? setError(projection, errorMessage) : false;
    }
    return true;
}

bool LibraryUserSyncStore::recordPlayback(
    const LibraryPlaybackRecord& record,
    const QString& accountId,
    qint64 baseRevision,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.transaction()) return false;
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO playback_history(asset_id,entry_id,played_at,position_ms,"
        "snapshot_title,snapshot_artist,snapshot_album,snapshot_source_url,"
        "snapshot_cover_url,snapshot_lyric_url,duration_ms,account_id,sync_state,sync_revision) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    query.addBindValue(record.assetId);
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
    query.addBindValue(accountId.trimmed());
    query.addBindValue(syncState(accountId));
    query.addBindValue(baseRevision);
    if (!query.exec())
    {
        database.rollback();
        return setError(query, errorMessage);
    }
    PendingUserMutation mutation;
    mutation.accountId = accountId;
    mutation.entityType = QStringLiteral("history");
    mutation.entityId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    mutation.baseRevision = baseRevision;
    mutation.payload.insert(QStringLiteral("asset_id"), record.assetId);
    mutation.payload.insert(QStringLiteral("position_ms"), record.positionMs);
    mutation.payload.insert(QStringLiteral("duration_ms"), record.durationMs);
    if (!enqueueOnDatabase(database, mutation, errorMessage))
    {
        database.rollback();
        return false;
    }
    QSqlQuery trim(database);
    if (!trim.exec(QStringLiteral(
            "DELETE FROM playback_history WHERE history_id NOT IN "
            "(SELECT history_id FROM playback_history ORDER BY played_at DESC,history_id DESC LIMIT 500)"))
        || !database.commit())
    {
        database.rollback();
        return setError(trim, errorMessage);
    }
    return true;
}

bool LibraryUserSyncStore::applyInboxState(
    const SyncedInboxMessage& message,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlQuery query(connection.get());
    query.prepare(QStringLiteral(
        "INSERT INTO inbox_projection(message_id,account_id,title,body,is_read,revision,updated_at) "
        "VALUES(?,?,?,?,?,?,?) ON CONFLICT(message_id,account_id) DO UPDATE SET "
        "title=excluded.title,body=excluded.body,is_read=excluded.is_read,"
        "revision=MAX(revision,excluded.revision),updated_at=excluded.updated_at"));
    query.addBindValue(message.messageId);
    query.addBindValue(message.accountId);
    query.addBindValue(message.title);
    query.addBindValue(message.body);
    query.addBindValue(message.read ? 1 : 0);
    query.addBindValue(message.revision);
    query.addBindValue(nowUtc());
    return query.exec() || setError(query, errorMessage);
}
