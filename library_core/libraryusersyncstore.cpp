#include "libraryusersyncstore.h"
#include "librarydatabase_p.h"

#include <QJsonDocument>
#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSet>
#include <QUuid>
#include <QVariant>

#include <utility>

namespace
{
constexpr int defaultWriterTimeoutMs = 3000;

class StoreDatabase final
{
public:
    StoreDatabase(const QString& path, QString* errorMessage, int timeoutMs = defaultWriterTimeoutMs)
        : m_name(QStringLiteral("QtMusicUserSync_%1")
                     .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
        , m_database(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name))
    {
        m_database.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=%1").arg(timeoutMs));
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

QString normalizedAccountId(const QString& accountId)
{
    const QString trimmed = accountId.trimmed();
    return trimmed.isEmpty() ? QStringLiteral("") : trimmed;
}

QString nonNullText(const QString& value)
{
    return value.isNull() ? QStringLiteral("") : value;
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
        "mutation_id=excluded.mutation_id,base_revision=excluded.base_revision,"
        "payload_json=excluded.payload_json,state='pending',"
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
        || !query.next() || query.value(0).toInt() < 4)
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
    QString* errorMessage,
    const QString& commandScope) const
{
    QList<PendingUserMutation> result;
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlQuery scopedTable(connection.get());
    scopedTable.exec(QStringLiteral("SELECT 1 FROM sqlite_master WHERE type='table' AND name='music_command_outbox'"));
    const bool scoped = !commandScope.isEmpty() && scopedTable.next();
    QSqlQuery query(connection.get());
    query.prepare(QStringLiteral(
        "SELECT mutation_id,account_id,entity_type,entity_id,base_revision,payload_json "
        "FROM sync_outbox WHERE account_id=? AND state IN ('pending','failed') "
        ) + (scoped ? QStringLiteral(
            "AND NOT EXISTS (SELECT 1 FROM music_command_outbox s WHERE s.mutation_id=sync_outbox.mutation_id AND s.scope<>?) "
            "AND NOT EXISTS (SELECT 1 FROM music_command_playlists p WHERE p.playlist_id=CASE "
            "WHEN entity_type='playlist' THEN entity_id WHEN entity_type='playlistItem' THEN json_extract(payload_json,'$.playlistId') END AND p.scope<>?) ") : QString())
        + QStringLiteral("ORDER BY created_at,mutation_id LIMIT ?"));
    query.addBindValue(accountId.trimmed());
    if (scoped) { query.addBindValue(commandScope); query.addBindValue(commandScope); }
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
    read.prepare(QStringLiteral(
        "SELECT account_id,entity_type,entity_id FROM sync_outbox "
        "WHERE mutation_id=?"));
    read.addBindValue(mutationId);
    if (!read.exec())
    {
        database.rollback();
        return setError(read, errorMessage);
    }
    if (!read.next())
    {
        return database.commit();
    }
    const QString accountId = read.value(0).toString();
    const QString entityType = read.value(1).toString();
    const QString entityId = read.value(2).toString();

    QSqlQuery projection(database);
    if (entityType == QStringLiteral("favorite"))
    {
        projection.prepare(QStringLiteral(
            "UPDATE favorites SET sync_state='synced',sync_revision=? "
            "WHERE asset_id=? AND account_id=?"));
    }
    else if (entityType == QStringLiteral("playlist"))
    {
        projection.prepare(QStringLiteral(
            "UPDATE playlists SET sync_state='synced',sync_revision=? "
            "WHERE playlist_id=? AND account_id=?"));
    }
    else if (entityType == QStringLiteral("playlistItem"))
    {
        projection.prepare(QStringLiteral(
            "UPDATE playlist_items SET sync_state='synced',sync_revision=? "
            "WHERE item_id=? AND account_id=?"));
    }
    else if (entityType == QStringLiteral("inboxState"))
    {
        projection.prepare(QStringLiteral(
            "UPDATE inbox_projection SET revision=MAX(revision,?) "
            "WHERE message_id=? AND account_id=?"));
    }
    if (!projection.lastQuery().isEmpty())
    {
        projection.addBindValue(revision);
        projection.addBindValue(entityId);
        projection.addBindValue(accountId);
        if (!projection.exec())
        {
            database.rollback();
            return setError(projection, errorMessage);
        }
    }
    QSqlQuery remove(database);
    remove.prepare(QStringLiteral("DELETE FROM sync_outbox WHERE mutation_id=?"));
    remove.addBindValue(mutationId);
    if (!remove.exec())
    {
        database.rollback();
        return setError(remove, errorMessage);
    }
    if (!database.commit())
    {
        database.rollback();
        if (errorMessage) *errorMessage = database.lastError().text();
        return false;
    }
    return true;
}

qint64 LibraryUserSyncStore::cursor(
    const QString& accountId,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlQuery query(connection.get());
    query.prepare(QStringLiteral(
        "SELECT cursor_revision FROM account_sync_state WHERE account_id=?"));
    query.addBindValue(accountId.trimmed());
    if (!query.exec())
    {
        setError(query, errorMessage);
        return 0;
    }
    return query.next() ? query.value(0).toLongLong() : 0;
}

int LibraryUserSyncStore::pendingCount(
    const QString& accountId,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlQuery query(connection.get());
    query.prepare(QStringLiteral(
        "SELECT COUNT(*) FROM sync_outbox WHERE account_id=? "
        "AND state IN ('pending','failed')"));
    query.addBindValue(accountId.trimmed());
    if (!query.exec() || !query.next())
    {
        setError(query, errorMessage);
        return 0;
    }
    return query.value(0).toInt();
}

QList<SyncedInboxMessage> LibraryUserSyncStore::inbox(
    const QString& accountId,
    QString* errorMessage) const
{
    return inboxByArchiveState(accountId, false, errorMessage);
}

QList<SyncedInboxMessage> LibraryUserSyncStore::archivedInbox(
    const QString& accountId,
    QString* errorMessage) const
{
    return inboxByArchiveState(accountId, true, errorMessage);
}

QList<SyncedInboxMessage> LibraryUserSyncStore::inboxByArchiveState(
    const QString& accountId, bool archived, QString* errorMessage) const
{
    QList<SyncedInboxMessage> result;
    if (accountId.trimmed().isEmpty()) return result;
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlQuery query(connection.get());
    query.prepare(QStringLiteral(
        "SELECT message_id,account_id,title,body,is_read,is_archived,is_deleted,revision,"
        "category,sender,received_at "
        "FROM inbox_projection WHERE account_id=? AND is_archived=? AND is_deleted=0 "
        "ORDER BY received_at DESC,message_id DESC"));
    query.addBindValue(accountId.trimmed());
    query.addBindValue(archived);
    if (!query.exec())
    {
        setError(query, errorMessage);
        return result;
    }
    while (query.next())
    {
        result.append(SyncedInboxMessage{
            query.value(0).toString(), query.value(1).toString(),
            query.value(2).toString(), query.value(3).toString(),
            query.value(4).toBool(), query.value(5).toBool(),
            query.value(6).toBool(), query.value(7).toLongLong(),
            query.value(8).toString(), query.value(9).toString(),
            query.value(10).toString()});
    }
    return result;
}

bool LibraryUserSyncStore::applyRemoteChanges(
    const QString& accountId,
    const QList<RemoteUserDataChange>& changes,
    qint64 cursorRevision,
    bool resetProjection,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.isOpen() || !database.transaction()) return false;

    if (resetProjection)
    {
        const QChar separator(0x1f);
        QSet<QString> pendingKeys;
        QSet<QString> pendingPlaylistParents;
        QSqlQuery pending(database);
        pending.prepare(QStringLiteral(
            "SELECT entity_type,entity_id,payload_json FROM sync_outbox "
            "WHERE account_id=? AND state IN ('pending','failed')"));
        pending.addBindValue(accountId);
        if (!pending.exec())
        {
            database.rollback();
            return setError(pending, errorMessage);
        }
        while (pending.next())
        {
            const QString type = pending.value(0).toString();
            const QString id = pending.value(1).toString();
            pendingKeys.insert(type + separator + id);
            if (type == QStringLiteral("playlistItem"))
            {
                const QJsonObject payload = QJsonDocument::fromJson(
                    pending.value(2).toByteArray()).object();
                pendingPlaylistParents.insert(
                    payload.value(QStringLiteral("playlistId")).toString());
            }
        }

        const auto clearRows = [&](const QString& selectStatement,
                                   const QString& deleteStatement,
                                   const QString& entityType,
                                   const QSet<QString>& additionallyProtected = {}) {
            QSqlQuery select(database);
            select.prepare(selectStatement);
            select.addBindValue(accountId);
            if (!select.exec()) return setError(select, errorMessage);
            while (select.next())
            {
                const QString id = select.value(0).toString();
                if (pendingKeys.contains(entityType + separator + id)
                    || additionallyProtected.contains(id))
                {
                    continue;
                }
                QSqlQuery remove(database);
                remove.prepare(deleteStatement);
                remove.addBindValue(id);
                remove.addBindValue(accountId);
                if (!remove.exec()) return setError(remove, errorMessage);
            }
            return true;
        };

        const bool cleared =
            clearRows(
                QStringLiteral("SELECT asset_id FROM favorites WHERE account_id=? AND sync_state='synced'"),
                QStringLiteral("DELETE FROM favorites WHERE asset_id=? AND account_id=?"),
                QStringLiteral("favorite"))
            && clearRows(
                QStringLiteral("SELECT item_id FROM playlist_items WHERE account_id=? AND sync_state='synced'"),
                QStringLiteral("DELETE FROM playlist_items WHERE item_id=? AND account_id=?"),
                QStringLiteral("playlistItem"))
            && clearRows(
                QStringLiteral("SELECT playlist_id FROM playlists WHERE account_id=? AND sync_state='synced'"),
                QStringLiteral("DELETE FROM playlists WHERE playlist_id=? AND account_id=?"),
                QStringLiteral("playlist"),
                pendingPlaylistParents);
        // Bootstrap contains message states, but not their content. Keep the
        // cached inbox until every content page has arrived successfully.
        if (!cleared)
        {
            database.rollback();
            return false;
        }

        QSqlQuery clearHistory(database);
        clearHistory.prepare(QStringLiteral(
            "DELETE FROM playback_history WHERE account_id=? AND sync_state='synced'"));
        clearHistory.addBindValue(accountId);
        if (!clearHistory.exec())
        {
            database.rollback();
            return setError(clearHistory, errorMessage);
        }
    }

    for (const RemoteUserDataChange& change : changes)
    {
        QSqlQuery pendingQuery(database);
        pendingQuery.prepare(QStringLiteral(
            "SELECT 1 FROM sync_outbox WHERE account_id=? AND entity_type=? "
            "AND entity_id=? AND state IN ('pending','failed') LIMIT 1"));
        pendingQuery.addBindValue(accountId);
        pendingQuery.addBindValue(change.entityType);
        pendingQuery.addBindValue(change.entityId);
        if (!pendingQuery.exec())
        {
            database.rollback();
            return setError(pendingQuery, errorMessage);
        }
        if (pendingQuery.next()) continue;

        QSqlQuery query(database);
        if (change.entityType == QStringLiteral("favorite"))
        {
            QSqlQuery resolve(database);
            resolve.prepare(QStringLiteral(
                "SELECT asset_id FROM media_assets WHERE asset_id=? OR legacy_id=? LIMIT 1"));
            resolve.addBindValue(change.entityId);
            resolve.addBindValue(change.entityId);
            if (!resolve.exec())
            {
                database.rollback();
                return setError(resolve, errorMessage);
            }
            if (!resolve.next()) continue;
            const QString assetId = resolve.value(0).toString();
            QSqlQuery localOverride(database);
            localOverride.prepare(QStringLiteral(
                "SELECT visible FROM local_visibility_overrides "
                "WHERE account_id=? AND entity_type='favorite' AND entity_id=? LIMIT 1"));
            localOverride.addBindValue(accountId);
            localOverride.addBindValue(assetId);
            if (!localOverride.exec())
            {
                database.rollback();
                return setError(localOverride, errorMessage);
            }
            if (localOverride.next() && localOverride.value(0).toBool()) continue;
            if (change.payload.value(QStringLiteral("liked")).toBool())
            {
                query.prepare(QStringLiteral(
                    "INSERT INTO favorites(asset_id,created_at,account_id,sync_state,sync_revision) "
                    "VALUES(?, ?, ?, 'synced', ?) ON CONFLICT(asset_id) DO UPDATE SET "
                    "account_id=excluded.account_id,sync_state='synced',"
                    "sync_revision=excluded.sync_revision"));
                query.addBindValue(assetId);
                query.addBindValue(nowUtc());
                query.addBindValue(accountId);
                query.addBindValue(change.revision);
            }
            else
            {
                query.prepare(QStringLiteral("DELETE FROM favorites WHERE asset_id=?"));
                query.addBindValue(assetId);
            }
        }
        else if (change.entityType == QStringLiteral("playlist"))
        {
            if (change.payload.value(QStringLiteral("deleted")).toBool())
            {
                query.prepare(QStringLiteral("DELETE FROM playlists WHERE playlist_id=?"));
                query.addBindValue(change.entityId);
            }
            else
            {
                query.prepare(QStringLiteral(
                    "INSERT INTO playlists(playlist_id,name,description,cover_path,created_at,updated_at,"
                    "account_id,sync_state,sync_revision) VALUES(?,?,?,?,?,?,?,'synced',?) "
                    "ON CONFLICT(playlist_id) DO UPDATE SET name=excluded.name,"
                    "description=excluded.description,cover_path=excluded.cover_path,"
                    "updated_at=excluded.updated_at,account_id=excluded.account_id,"
                    "sync_state='synced',sync_revision=excluded.sync_revision"));
                query.addBindValue(change.entityId);
                query.addBindValue(change.payload.value(QStringLiteral("title")).toString());
                query.addBindValue(change.payload.value(QStringLiteral("description")).toString());
                query.addBindValue(change.payload.value(QStringLiteral("coverUrl")).toString());
                query.addBindValue(nowUtc());
                query.addBindValue(nowUtc());
                query.addBindValue(accountId);
                query.addBindValue(change.revision);
            }
        }
        else if (change.entityType == QStringLiteral("playlistItem"))
        {
            if (change.payload.value(QStringLiteral("deleted")).toBool())
            {
                query.prepare(QStringLiteral("DELETE FROM playlist_items WHERE item_id=?"));
                query.addBindValue(change.entityId);
            }
            else
            {
                QSqlQuery resolve(database);
                // 远端 playlistItem 变更不带标题，而 snapshot_title 是 NOT NULL：
                // 绑定空 QString 会写入 SQL NULL 直接违反约束并回滚整个批次，因此回落到本地资产标题。
                resolve.prepare(QStringLiteral(
                    "SELECT asset_id, title FROM media_assets WHERE asset_id=? OR legacy_id=? LIMIT 1"));
                const QString mediaId = change.payload.value(QStringLiteral("mediaId")).toString();
                resolve.addBindValue(mediaId);
                resolve.addBindValue(mediaId);
                if (!resolve.exec())
                {
                    database.rollback();
                    return setError(resolve, errorMessage);
                }
                if (!resolve.next()) continue;
                query.prepare(QStringLiteral(
                    "INSERT INTO playlist_items(item_id,playlist_id,asset_id,position,snapshot_title,"
                    "added_at,account_id,sync_state,sync_revision) VALUES(?,?,?,?,?,?,?,'synced',?) "
                    "ON CONFLICT(item_id) DO UPDATE SET playlist_id=excluded.playlist_id,"
                    "asset_id=excluded.asset_id,position=excluded.position,account_id=excluded.account_id,"
                    "sync_state='synced',sync_revision=excluded.sync_revision"));
                query.addBindValue(change.entityId);
                query.addBindValue(change.payload.value(QStringLiteral("playlistId")).toString());
                query.addBindValue(resolve.value(0).toString());
                query.addBindValue(change.payload.value(QStringLiteral("position")).toInt());
                query.addBindValue(resolve.value(1).toString());
                query.addBindValue(nowUtc());
                query.addBindValue(accountId);
                query.addBindValue(change.revision);
            }
        }
        else if (change.entityType == QStringLiteral("history"))
        {
            QSqlQuery resolve(database);
            // 同 playlistItem：远端 history 变更不含 title，snapshot_title NOT NULL 必须给真实值。
            resolve.prepare(QStringLiteral(
                "SELECT asset_id, title FROM media_assets WHERE asset_id=? OR legacy_id=? LIMIT 1"));
            const QString mediaId = change.payload.value(QStringLiteral("mediaId")).toString();
            resolve.addBindValue(mediaId);
            resolve.addBindValue(mediaId);
            if (!resolve.exec())
            {
                database.rollback();
                return setError(resolve, errorMessage);
            }
            if (!resolve.next()) continue;
            query.prepare(QStringLiteral(
                "INSERT INTO playback_history(asset_id,played_at,position_ms,snapshot_title,"
                "duration_ms,account_id,sync_state,sync_revision) "
                "VALUES(?,?,?,?,0,?,'synced',?)"));
            query.addBindValue(resolve.value(0).toString());
            query.addBindValue(QDateTime::fromMSecsSinceEpoch(
                static_cast<qint64>(change.payload.value(QStringLiteral("playedAtMs")).toDouble()),
                Qt::UTC).toString(Qt::ISODateWithMs));
            query.addBindValue(static_cast<qint64>(
                change.payload.value(QStringLiteral("positionMs")).toDouble()));
            query.addBindValue(resolve.value(1).toString());
            query.addBindValue(accountId);
            query.addBindValue(change.revision);
        }
        else if (change.entityType == QStringLiteral("inboxState"))
        {
            const bool deleted = !change.payload.value(QStringLiteral("deletedAtMs")).isNull()
                && !change.payload.value(QStringLiteral("deletedAtMs")).isUndefined();
            query.prepare(QStringLiteral(
                "INSERT INTO inbox_projection(message_id,account_id,title,body,is_read,is_archived,"
                "is_deleted,revision,updated_at) VALUES(?,?, '', '',?,?,?,?,?) "
                "ON CONFLICT(message_id,account_id) DO UPDATE SET "
                "is_read=excluded.is_read,is_archived=excluded.is_archived,"
                "is_deleted=excluded.is_deleted,revision=excluded.revision,updated_at=excluded.updated_at"));
            query.addBindValue(change.entityId);
            query.addBindValue(accountId);
            query.addBindValue(!change.payload.value(QStringLiteral("readAtMs")).isNull()
                               && !change.payload.value(QStringLiteral("readAtMs")).isUndefined());
            query.addBindValue(!change.payload.value(QStringLiteral("archivedAtMs")).isNull()
                               && !change.payload.value(QStringLiteral("archivedAtMs")).isUndefined());
            query.addBindValue(deleted);
            query.addBindValue(change.revision);
            query.addBindValue(nowUtc());
        }
        else
        {
            continue;
        }
        if (!query.exec())
        {
            database.rollback();
            return setError(query, errorMessage);
        }
    }

    QSqlQuery cursorQuery(database);
    cursorQuery.prepare(QStringLiteral(
        "INSERT INTO account_sync_state(account_id,cursor_revision,updated_at) VALUES(?,?,?) "
        "ON CONFLICT(account_id) DO UPDATE SET cursor_revision=excluded.cursor_revision,"
        "updated_at=excluded.updated_at"));
    cursorQuery.addBindValue(accountId);
    cursorQuery.addBindValue(cursorRevision);
    cursorQuery.addBindValue(nowUtc());
    if (!cursorQuery.exec() || !database.commit())
    {
        database.rollback();
        return setError(cursorQuery, errorMessage);
    }
    return true;
}

bool LibraryUserSyncStore::replaceInboxMessages(
    const QString& accountId,
    const QList<SyncedInboxMessage>& messages,
    qint64 revision,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.isOpen() || !database.transaction()) return false;
    QSet<QString> pendingIds;
    QSqlQuery pending(database);
    pending.prepare(QStringLiteral(
        "SELECT entity_id FROM sync_outbox WHERE account_id=? "
        "AND entity_type='inboxState' AND state IN ('pending','failed')"));
    pending.addBindValue(accountId);
    if (!pending.exec())
    {
        database.rollback();
        return setError(pending, errorMessage);
    }
    while (pending.next()) pendingIds.insert(pending.value(0).toString());
    QSet<QString> receivedIds;
    for (const SyncedInboxMessage& message : messages)
    {
        receivedIds.insert(message.messageId);
        // A pull may finish after a local read/archive/delete. Refresh content while
        // preserving that unsent state until its mutation is acknowledged.
        const bool preserveState = pendingIds.contains(message.messageId);
        QSqlQuery query(database);
        query.prepare(QStringLiteral(
            "INSERT INTO inbox_projection(message_id,account_id,title,body,category,sender,"
            "received_at,is_read,is_archived,is_deleted,revision,updated_at) "
            "VALUES(?,?,?,?,?,?,?,?,?,?,?,?) "
            "ON CONFLICT(message_id,account_id) DO UPDATE SET title=excluded.title,"
            "body=excluded.body,category=excluded.category,sender=excluded.sender,"
            "received_at=excluded.received_at,")
            + (preserveState ? QString() : QStringLiteral(
                "is_read=excluded.is_read,is_archived=excluded.is_archived,"
                "is_deleted=excluded.is_deleted,"))
            + QStringLiteral("revision=MAX(revision,excluded.revision),updated_at=excluded.updated_at"));
        query.addBindValue(message.messageId);
        query.addBindValue(accountId);
        query.addBindValue(nonNullText(message.title));
        query.addBindValue(nonNullText(message.body));
        query.addBindValue(nonNullText(message.category));
        query.addBindValue(nonNullText(message.sender));
        query.addBindValue(nonNullText(message.receivedAt));
        query.addBindValue(message.read);
        query.addBindValue(message.archived);
        query.addBindValue(message.deleted);
        query.addBindValue(qMax(revision, message.revision));
        query.addBindValue(nowUtc());
        if (!query.exec())
        {
            database.rollback();
            return setError(query, errorMessage);
        }
    }
    QSqlQuery existing(database);
    existing.prepare(QStringLiteral("SELECT message_id FROM inbox_projection WHERE account_id=?"));
    existing.addBindValue(accountId);
    if (!existing.exec())
    {
        database.rollback();
        return setError(existing, errorMessage);
    }
    QStringList removedIds;
    while (existing.next())
    {
        const QString id = existing.value(0).toString();
        if (!receivedIds.contains(id) && !pendingIds.contains(id)) removedIds.append(id);
    }
    existing.finish();
    for (const QString& id : removedIds)
    {
        QSqlQuery remove(database);
        remove.prepare(QStringLiteral("DELETE FROM inbox_projection WHERE account_id=? AND message_id=?"));
        remove.addBindValue(accountId);
        remove.addBindValue(id);
        if (!remove.exec())
        {
            database.rollback();
            return setError(remove, errorMessage);
        }
    }
    return database.commit();
}

bool LibraryUserSyncStore::setInboxState(
    const SyncedInboxMessage& message,
    const QString& accountId,
    qint64 baseRevision,
    QString* errorMessage) const
{
    if (accountId.trimmed().isEmpty() || message.messageId.trimmed().isEmpty()
        || message.accountId != accountId)
    {
        if (errorMessage) *errorMessage = QStringLiteral("站内信不属于当前账户");
        return false;
    }
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.isOpen() || !database.transaction()) return false;
    QSqlQuery previous(database);
    previous.prepare(QStringLiteral(
        "SELECT is_read,is_archived,is_deleted FROM inbox_projection "
        "WHERE account_id=? AND message_id=?"));
    previous.addBindValue(accountId);
    previous.addBindValue(message.messageId);
    if (!previous.exec())
    {
        database.rollback();
        return setError(previous, errorMessage);
    }
    const bool unchanged = previous.next()
        && previous.value(0).toBool() == message.read
        && previous.value(1).toBool() == message.archived
        && previous.value(2).toBool() == message.deleted;
    previous.finish();
    if (unchanged) return database.commit();
    QSqlQuery query(database);
    query.prepare(QStringLiteral(
        "INSERT INTO inbox_projection(message_id,account_id,title,body,category,sender,received_at,"
        "is_read,is_archived,is_deleted,revision,updated_at) VALUES(?,?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(message_id,account_id) DO UPDATE SET is_read=excluded.is_read,"
        "is_archived=excluded.is_archived,is_deleted=excluded.is_deleted,updated_at=excluded.updated_at"));
    query.addBindValue(message.messageId);
    query.addBindValue(accountId);
    query.addBindValue(nonNullText(message.title));
    query.addBindValue(nonNullText(message.body));
    query.addBindValue(nonNullText(message.category));
    query.addBindValue(nonNullText(message.sender));
    query.addBindValue(nonNullText(message.receivedAt));
    query.addBindValue(message.read);
    query.addBindValue(message.archived);
    query.addBindValue(message.deleted);
    query.addBindValue(baseRevision);
    query.addBindValue(nowUtc());
    PendingUserMutation mutation;
    mutation.accountId = accountId;
    mutation.entityType = QStringLiteral("inboxState");
    mutation.entityId = message.messageId;
    mutation.baseRevision = baseRevision;
    const qint64 timestamp = QDateTime::currentMSecsSinceEpoch();
    mutation.payload = {
        {QStringLiteral("readAtMs"), message.read ? QJsonValue(timestamp) : QJsonValue::Null},
        {QStringLiteral("archivedAtMs"), message.archived ? QJsonValue(timestamp) : QJsonValue::Null},
        {QStringLiteral("deletedAtMs"), message.deleted ? QJsonValue(timestamp) : QJsonValue::Null}
    };
    if (!query.exec() || !enqueueOnDatabase(database, mutation, errorMessage)
        || !database.commit())
    {
        database.rollback();
        return query.lastError().isValid() ? setError(query, errorMessage) : false;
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
    return writeFavorite(assetId, liked, accountId, baseRevision, defaultWriterTimeoutMs, errorMessage)
        == FavoriteWriteResult::Saved;
}

FavoriteWriteResult LibraryUserSyncStore::trySetFavorite(
    const QString& assetId, bool liked, const QString& accountId,
    qint64 baseRevision, QString* errorMessage) const
{
    return writeFavorite(assetId, liked, accountId, baseRevision, 0, errorMessage);
}

FavoriteWriteResult LibraryUserSyncStore::writeFavorite(
    const QString& assetId, bool liked, const QString& accountId,
    qint64 baseRevision, int lockTimeoutMs, QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage, lockTimeoutMs);
    QSqlDatabase& database = connection.get();
    if (!database.isOpen()) return FavoriteWriteResult::Failed;
    // Acquire the writer before resolving the asset. Upgrading a deferred read
    // transaction while the scanner writes can fail without waiting at all.
    QSqlQuery begin(database);
    if (!begin.exec(QStringLiteral("BEGIN IMMEDIATE")))
    {
        setError(begin, errorMessage);
        // The low byte is SQLite's primary result, including extended BUSY codes.
        constexpr int sqliteBusy = 5;
        const auto code = begin.lastError().nativeErrorCode().toInt();
        return (code & 0xff) == sqliteBusy ? FavoriteWriteResult::Busy : FavoriteWriteResult::Failed;
    }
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
        return FavoriteWriteResult::Failed;
    }
    const QString resolvedAssetId = resolve.value(0).toString();
    resolve.finish();
    QSqlQuery clearOverride(database);
    clearOverride.prepare(QStringLiteral(
        "DELETE FROM local_visibility_overrides "
        "WHERE account_id=? AND entity_type='favorite' AND entity_id=?"));
    clearOverride.addBindValue(accountId.trimmed());
    clearOverride.addBindValue(resolvedAssetId);
    if (!clearOverride.exec())
    {
        database.rollback();
        setError(clearOverride, errorMessage);
        return FavoriteWriteResult::Failed;
    }
    QSqlQuery projection(database);
    if (liked)
    {
        projection.prepare(QStringLiteral(
            "INSERT INTO favorites(asset_id,created_at,account_id,sync_state,sync_revision) "
            "VALUES(?,?,?,?,?) ON CONFLICT(asset_id) DO UPDATE SET "
            "account_id=excluded.account_id,sync_state=excluded.sync_state"));
        projection.addBindValue(resolvedAssetId);
        projection.addBindValue(nowUtc());
        projection.addBindValue(normalizedAccountId(accountId));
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
        if (projection.lastError().isValid()) setError(projection, errorMessage);
        else if (errorMessage && database.lastError().isValid()) *errorMessage = database.lastError().text();
        database.rollback();
        return FavoriteWriteResult::Failed;
    }
    return FavoriteWriteResult::Saved;
}

bool LibraryUserSyncStore::setFavoriteDeviceOverride(
    const QString& assetId,
    const QString& accountId,
    bool visible,
    bool keepLocalFavorite,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.isOpen() || !database.transaction()) return false;

    QSqlQuery resolve(database);
    resolve.prepare(QStringLiteral(
        "SELECT asset_id FROM media_assets WHERE asset_id=? OR legacy_id=? LIMIT 1"));
    resolve.addBindValue(assetId);
    resolve.addBindValue(assetId);
    if (!resolve.exec() || !resolve.next())
    {
        database.rollback();
        if (errorMessage) *errorMessage = QStringLiteral("收藏资产不存在");
        return false;
    }
    const QString resolvedAssetId = resolve.value(0).toString();

    QSqlQuery overrideQuery(database);
    overrideQuery.prepare(QStringLiteral(
        "INSERT INTO local_visibility_overrides(account_id,entity_type,entity_id,visible,updated_at) "
        "VALUES(?,'favorite',?,?,?) ON CONFLICT(account_id,entity_type,entity_id) "
        "DO UPDATE SET visible=excluded.visible,updated_at=excluded.updated_at"));
    overrideQuery.addBindValue(accountId.trimmed());
    overrideQuery.addBindValue(resolvedAssetId);
    overrideQuery.addBindValue(visible);
    overrideQuery.addBindValue(nowUtc());
    if (!overrideQuery.exec())
    {
        database.rollback();
        return setError(overrideQuery, errorMessage);
    }

    if (keepLocalFavorite)
    {
        QSqlQuery favorite(database);
        favorite.prepare(QStringLiteral(
            "INSERT INTO favorites(asset_id,created_at,account_id,sync_state,sync_revision) "
            "VALUES(?,?,'','local_only',0) ON CONFLICT(asset_id) DO UPDATE SET "
            "account_id='',sync_state='local_only',sync_revision=0"));
        favorite.addBindValue(resolvedAssetId);
        favorite.addBindValue(nowUtc());
        if (!favorite.exec())
        {
            database.rollback();
            return setError(favorite, errorMessage);
        }
        QSqlQuery discardPending(database);
        discardPending.prepare(QStringLiteral(
            "DELETE FROM sync_outbox WHERE account_id=? AND entity_type='favorite' AND entity_id=?"));
        discardPending.addBindValue(accountId.trimmed());
        discardPending.addBindValue(resolvedAssetId);
        if (!discardPending.exec())
        {
            database.rollback();
            return setError(discardPending, errorMessage);
        }
    }
    return database.commit();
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
    projection.addBindValue(normalizedAccountId(accountId));
    projection.addBindValue(syncState(accountId));
    projection.addBindValue(baseRevision);
    PendingUserMutation mutation;
    mutation.accountId = accountId;
    mutation.entityType = QStringLiteral("playlist");
    mutation.entityId = playlist.playlistId;
    mutation.baseRevision = baseRevision;
    mutation.payload = {{QStringLiteral("title"), playlist.name},
                        {QStringLiteral("description"), playlist.description},
                        {QStringLiteral("coverUrl"), playlist.coverPath}};
    if (!projection.exec() || !enqueueOnDatabase(database, mutation, errorMessage)
        || !database.commit())
    {
        database.rollback();
        return projection.lastError().isValid() ? setError(projection, errorMessage) : false;
    }
    return true;
}

bool LibraryUserSyncStore::deletePlaylist(
    const QString& playlistId,
    const QString& accountId,
    qint64 baseRevision,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.isOpen() || !database.transaction()) return false;
    QSqlQuery remove(database);
    remove.prepare(QStringLiteral("DELETE FROM playlists WHERE playlist_id=?"));
    remove.addBindValue(playlistId);
    PendingUserMutation mutation;
    mutation.accountId = accountId;
    mutation.entityType = QStringLiteral("playlist");
    mutation.entityId = playlistId;
    mutation.baseRevision = baseRevision;
    mutation.payload = {
        {QStringLiteral("title"), QString()},
        {QStringLiteral("description"), QString()},
        {QStringLiteral("coverUrl"), QString()},
        {QStringLiteral("deleted"), true}
    };
    if (!remove.exec() || remove.numRowsAffected() <= 0
        || !enqueueOnDatabase(database, mutation, errorMessage)
        || !database.commit())
    {
        database.rollback();
        return remove.lastError().isValid() ? setError(remove, errorMessage) : false;
    }
    return true;
}

bool LibraryUserSyncStore::addPlaylistItem(
    const QString& playlistId,
    const LibraryPlaylistItem& item,
    const QString& accountId,
    qint64 baseRevision,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.isOpen() || !database.transaction()) return false;
    LibraryDb::EntryIdentity saved;
    if (!LibraryDb::resolvePlaylistEntry(database, item, LibraryDb::PlaylistLookup::RequireAsset,
                                         &saved, errorMessage))
    {
        database.rollback();
        return false;
    }
    if (saved.assetId.isEmpty())
    {
        database.rollback();
        if (errorMessage) *errorMessage = QStringLiteral("歌单歌曲尚未进入 LibraryCore");
        return false;
    }
    QSqlQuery duplicate(database);
    duplicate.prepare(QStringLiteral(
        "SELECT 1 FROM playlist_items WHERE playlist_id=? AND asset_id=? LIMIT 1"));
    duplicate.addBindValue(playlistId);
    duplicate.addBindValue(saved.assetId);
    if (!duplicate.exec())
    {
        database.rollback();
        return setError(duplicate, errorMessage);
    }
    if (duplicate.next())
    {
        database.rollback();
        return true;
    }
    QSqlQuery next(database);
    next.prepare(QStringLiteral(
        "SELECT COALESCE(MAX(position),-1)+1 FROM playlist_items WHERE playlist_id=?"));
    next.addBindValue(playlistId);
    if (!next.exec() || !next.next())
    {
        database.rollback();
        return setError(next, errorMessage);
    }
    const QString itemId = item.itemId.isEmpty()
        ? QUuid::createUuid().toString(QUuid::WithoutBraces) : item.itemId;
    const int position = item.position > 0 ? item.position : next.value(0).toInt();
    QSqlQuery insert(database);
    insert.prepare(QStringLiteral(
        "INSERT INTO playlist_items(item_id,playlist_id,entry_id,asset_id,position,snapshot_title,"
        "snapshot_artist,snapshot_album,snapshot_source_url,added_at,account_id,sync_state,"
        "sync_revision) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    insert.addBindValue(itemId);
    insert.addBindValue(playlistId);
    insert.addBindValue(saved.entryId.isEmpty() ? QVariant() : QVariant(saved.entryId));
    insert.addBindValue(saved.assetId);
    insert.addBindValue(position);
    insert.addBindValue(item.title);
    insert.addBindValue(item.artist);
    insert.addBindValue(item.album);
    insert.addBindValue(item.sourceUrl);
    insert.addBindValue(nowUtc());
    insert.addBindValue(normalizedAccountId(accountId));
    insert.addBindValue(syncState(accountId));
    insert.addBindValue(baseRevision);
    PendingUserMutation mutation;
    mutation.accountId = accountId;
    mutation.entityType = QStringLiteral("playlistItem");
    mutation.entityId = itemId;
    mutation.baseRevision = baseRevision;
    mutation.payload = {
        {QStringLiteral("playlistId"), playlistId},
        {QStringLiteral("mediaId"), saved.assetId},
        {QStringLiteral("position"), position},
        {QStringLiteral("deleted"), false}
    };
    if (!insert.exec() || !enqueueOnDatabase(database, mutation, errorMessage)
        || !database.commit())
    {
        database.rollback();
        return insert.lastError().isValid() ? setError(insert, errorMessage) : false;
    }
    return true;
}

bool LibraryUserSyncStore::removePlaylistItem(
    const QString& playlistId,
    const QString& assetOrLegacyId,
    const QString& accountId,
    qint64 baseRevision,
    QString* errorMessage) const
{
    StoreDatabase connection(m_databasePath, errorMessage);
    QSqlDatabase& database = connection.get();
    if (!database.isOpen() || !database.transaction()) return false;
    QSqlQuery find(database);
    find.prepare(QStringLiteral(
        "SELECT pi.item_id,pi.asset_id,pi.position FROM playlist_items pi "
        "JOIN media_assets a ON a.asset_id=pi.asset_id WHERE pi.playlist_id=? "
        "AND (a.asset_id=? OR a.legacy_id=?) LIMIT 1"));
    find.addBindValue(playlistId);
    find.addBindValue(assetOrLegacyId);
    find.addBindValue(assetOrLegacyId);
    if (!find.exec() || !find.next())
    {
        database.rollback();
        if (errorMessage) *errorMessage = QStringLiteral("歌单项目不存在");
        return false;
    }
    const QString itemId = find.value(0).toString();
    QSqlQuery remove(database);
    remove.prepare(QStringLiteral("DELETE FROM playlist_items WHERE item_id=?"));
    remove.addBindValue(itemId);
    PendingUserMutation mutation;
    mutation.accountId = accountId;
    mutation.entityType = QStringLiteral("playlistItem");
    mutation.entityId = itemId;
    mutation.baseRevision = baseRevision;
    mutation.payload = {
        {QStringLiteral("playlistId"), playlistId},
        {QStringLiteral("mediaId"), find.value(1).toString()},
        {QStringLiteral("position"), find.value(2).toInt()},
        {QStringLiteral("deleted"), true}
    };
    if (!remove.exec() || !enqueueOnDatabase(database, mutation, errorMessage)
        || !database.commit())
    {
        database.rollback();
        return remove.lastError().isValid() ? setError(remove, errorMessage) : false;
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
    query.addBindValue(normalizedAccountId(accountId));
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
    mutation.payload.insert(QStringLiteral("mediaId"), record.assetId);
    mutation.payload.insert(QStringLiteral("playedAtMs"), QDateTime::currentMSecsSinceEpoch());
    mutation.payload.insert(QStringLiteral("positionMs"), record.positionMs);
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
        "INSERT INTO inbox_projection(message_id,account_id,title,body,category,sender,received_at,"
        "is_read,is_archived,is_deleted,revision,updated_at) VALUES(?,?,?,?,?,?,?,?,?,?,?,?) "
        "ON CONFLICT(message_id,account_id) DO UPDATE SET "
        "title=excluded.title,body=excluded.body,category=excluded.category,"
        "sender=excluded.sender,received_at=excluded.received_at,is_read=excluded.is_read,"
        "is_archived=excluded.is_archived,is_deleted=excluded.is_deleted,"
        "revision=MAX(revision,excluded.revision),updated_at=excluded.updated_at"));
    query.addBindValue(message.messageId);
    query.addBindValue(message.accountId);
    query.addBindValue(nonNullText(message.title));
    query.addBindValue(nonNullText(message.body));
    query.addBindValue(nonNullText(message.category));
    query.addBindValue(nonNullText(message.sender));
    query.addBindValue(nonNullText(message.receivedAt));
    query.addBindValue(message.read ? 1 : 0);
    query.addBindValue(message.archived ? 1 : 0);
    query.addBindValue(message.deleted ? 1 : 0);
    query.addBindValue(message.revision);
    query.addBindValue(nowUtc());
    return query.exec() || setError(query, errorMessage);
}
