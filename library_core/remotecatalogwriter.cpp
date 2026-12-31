#include "librarycore.h"
#include "librarydatabase_p.h"
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

using namespace LibraryDb;

namespace
{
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

// Prepare once per transaction. Keep row order for content deduplication and favorite migration.
struct RemoteWriteBatch
{
    RemoteWriteBatch(QSqlDatabase& database, const QString& serverId)
        : exact(database), previous(database), asset(database), projected(database),
          rootId(remoteRootId(serverId)), timestamp(nowUtc())
    {
        exact.prepare(QStringLiteral(
            "SELECT asset_id FROM media_assets WHERE full_content_hash=? LIMIT 1"));
        previous.prepare(QStringLiteral(
            "SELECT asset_id FROM library_entries WHERE entry_id=?"));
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
    }
    QSqlQuery exact, previous, asset, projected;
    const QString rootId, timestamp;
};

bool upsertRemoteEntry(
    QSqlDatabase& database,
    const QString& serverId,
    RemoteWriteBatch& batch,
    const RemoteCatalogEntry& entry,
    QString* errorMessage)
{
    const auto& rootId = batch.rootId;
    const QString entryId = remoteEntryId(serverId, entry.mediaId);
    QString assetId;
    if (!entry.contentHash.isEmpty())
    {
        auto& exact = batch.exact;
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
        exact.finish();
    }
    if (assetId.isEmpty())
    {
        assetId = remoteAssetId(serverId, entry.mediaId, entry.versionTag);
    }
    const QString fingerprint = remoteFingerprint(
        serverId, entry.mediaId, entry.versionTag);
    const auto& now = batch.timestamp;

    QString previousAssetId;
    auto& previous = batch.previous;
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
    previous.finish();

    auto& asset = batch.asset;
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

    auto& projected = batch.projected;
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

    RemoteWriteBatch batch(database, snapshot.serverId);
    for (const RemoteCatalogEntry& entry : snapshot.entries)
    {
        if (!upsertRemoteEntry(database, snapshot.serverId, batch, entry, errorMessage))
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

    RemoteWriteBatch batch(database, revision.serverId);
    for (const RemoteCatalogChange& change : revision.changes)
    {
        const bool applied = change.kind == RemoteCatalogChangeKind::Remove
            ? tombstoneRemoteEntry(database, revision.serverId,
                                   change.mediaId, errorMessage)
            : upsertRemoteEntry(database, revision.serverId, batch,
                                change.entry, errorMessage);
        if (!applied)
        {
            database.rollback();
            return false;
        }
    }
    // A successful delta can be empty after a reconnect. Unchanged entries
    // are still present on this server. Removed and ignored entries stay put.
    QSqlQuery reconnect(database);
    reconnect.prepare(QStringLiteral(
        "UPDATE library_entries SET state='available',updated_at=? "
        "WHERE root_id=? AND state='offline'"));
    reconnect.addBindValue(nowUtc());
    reconnect.addBindValue(remoteRootId(revision.serverId));
    if (!reconnect.exec())
    {
        if (errorMessage) *errorMessage = reconnect.lastError().text();
        database.rollback();
        return false;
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
