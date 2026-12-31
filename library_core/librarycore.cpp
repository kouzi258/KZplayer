#include "librarycore.h"
#include "librarydatabase_p.h"
#include "localfilescan_p.h"
#include "user_data/applicationpaths.h"
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>
#include <algorithm>

using namespace LibraryDb;
using LocalFileScan::normalizedPath;

namespace
{
constexpr int kHistoryLimit = 500;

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
        if (!checkReadOnlySchema(database, &result.message))
            return result;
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
        "SELECT path, recursive, kind FROM library_roots WHERE root_id=?"));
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
    const auto kind = rootKindFromText(rootQuery.value(2).toString());
    rootQuery.finish();
    if (kind == LibraryRootKind::Remote)
    {
        result.errors.append(QStringLiteral("远端曲库由服务器同步，无法在本机扫描"));
        return result;
    }
    if (cancelled && cancelled())
    {
        result.cancelled = true;
        return result;
    }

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
            "WHERE root_id=? AND state NOT IN ('offline', 'ignored', 'removed')"));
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

    const auto plan = LocalFileScan::inspect(database, rootPath, recursive, m_metadataReader, cancelled, result);
    if (cancelled && cancelled()) result.cancelled = true;
    if (!result.succeeded())
        return result;

    if (!database.transaction())
    {
        result.errors.append(database.lastError().text());
        return result;
    }
    const QString scanTime = nowUtc();
    if (!LocalFileScan::markMissing(database, plan, scanTime, cancelled, result))
    {
        database.rollback();
        return result;
    }

    for (const auto& input : plan.entries)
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
        ignored.addBindValue(input.relativePath);
        if (!ignored.exec())
        {
            database.rollback();
            result.errors.append(ignored.lastError().text());
            return result;
        }
        if (ignored.next())
        {
            if (ignored.value(0).toString() == input.fingerprint)
            {
                ++result.ignored;
                continue;
            }
            QSqlQuery clearIgnored(database);
            clearIgnored.prepare(QStringLiteral(
                "DELETE FROM ignored_entries WHERE root_id=? AND relative_path=?"));
            clearIgnored.addBindValue(rootId);
            clearIgnored.addBindValue(input.relativePath);
            if (!clearIgnored.exec())
            {
                database.rollback();
                result.errors.append(clearIgnored.lastError().text());
                return result;
            }
        }

        if (!upsertEntry(database, input, &result, nullptr, &error))
        {
            database.rollback();
            result.errors.append(error);
            return result;
        }
    }

    if (cancelled && cancelled())
    {
        database.rollback();
        result.cancelled = true;
        return result;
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
        "pi.position,pi.added_at,COALESCE(a.version_tag,''),COALESCE(e.content_type,''),"
        "COALESCE(e.file_size,-1) "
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
            query.value(14).toInt(), query.value(15).toString(),
            query.value(16).toString(), query.value(17).toString(), query.value(18).toLongLong()});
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
    EntryIdentity saved;
    if (!resolvePlaylistEntry(database, item, PlaylistLookup::AllowUrlFallback, &saved, errorMessage))
        return false;
    const auto& [assetId, entryId] = saved;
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
    const QString& applicationDirectory, bool portable)
{
    const QString appDir = normalizedPath(applicationDirectory);
    QList<LibraryRootSpec> roots;
    QSet<QString> seen;

    auto candidates = QtMusicPaths::musicDirectories(appDir, portable);
    const QString managedPath = normalizedPath(candidates.takeFirst());
    QDir().mkpath(managedPath);
    LibraryRootSpec managed;
    managed.path = managedPath;
    managed.kind = LibraryRootKind::Managed;
    managed.rootId = deterministicId(
        QStringLiteral("root_"), comparisonPath(managedPath).toUtf8());
    roots.append(managed);
    seen.insert(comparisonPath(managedPath));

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
