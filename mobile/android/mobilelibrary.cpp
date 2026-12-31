#include "mobilelibrary.h"
#include "account_sync/accountsessionruntime.h"
#include "account_sync/userdatasyncruntime.h"
#include "interface/ILanConnectionService.h"
#include "lan_connection/lancatalogclient.h"
#include "library_core/librarycore.h"
#include "library_core/libraryuserdatacoordinator.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QTimer>
#include <limits>
#include <utility>

namespace {
QVariantMap inboxRow(const SyncedInboxMessage& item, bool includeBody = false)
{
    QVariantMap row{{"id", item.messageId}, {"title", item.title}, {"sender", item.sender},
        {"receivedAt", QDateTime::fromString(item.receivedAt, Qt::ISODateWithMs).toLocalTime().toString(QStringLiteral("MM-dd HH:mm"))},
        {"read", item.read}, {"archived", item.archived},
        {"preview", item.body.simplified().left(100)}};
    if (includeBody) row.insert("body", item.body);
    return row;
}
QString durationText(qint64 milliseconds)
{
    const qint64 seconds = qMax<qint64>(0, milliseconds / 1000);
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}
}

MobileLibrary::MobileLibrary(const QString& databaseDirectory, ILanConnectionService* connections,
                             AccountSessionRuntime* accounts, QObject* parent)
    : QObject(parent), m_databaseDirectory(databaseDirectory), m_connections(connections), m_accounts(accounts)
{
}
MobileLibrary::~MobileLibrary()
{
    // Stop network callbacks while presentation models and their guard fields still exist.
    m_ready = false;
    m_sync.reset();
    if (m_catalog) {
        m_catalog->disconnect(this);
        m_catalog->cancelPendingOperations();
        m_catalog.reset();
    }
}

QString MobileLibrary::desiredScope() const
{
    if (m_serverId.isEmpty()) return {};
    const auto session = m_accounts->snapshot();
    const QString user = session.serverId == m_serverId ? session.userId : QString();
    // Structured identity avoids collisions and keeps user-controlled IDs out of paths.
    return QString::fromUtf8(QJsonDocument(QJsonArray{m_serverId, user}).toJson(QJsonDocument::Compact));
}
bool MobileLibrary::isCurrent() const
{
    return m_ready && !m_scope.isEmpty() && m_scope == desiredScope();
}
void MobileLibrary::setServer(const QString& serverId)
{
    m_serverId = serverId;
    if (m_scope != desiredScope()) {
        scheduleReopen();
        return;
    }
    if (!isCurrent()) return;
    const bool online = m_connections->requestContext(m_serverId).isValid();
    const bool reconnected = online && !m_wasOnline;
    m_wasOnline = online;
    if (reconnected) {
        fetchCatalog();
        if (m_sync) m_sync->synchronize();
    }
    // Availability is projected from the live trusted connection, not a persisted online flag.
    projectTracks();
    emit changed();
}
void MobileLibrary::scheduleReopen()
{
    if (m_reopenQueued) return;
    m_reopenQueued = true;
    m_ready = false;
    m_tracks.replace({});
    m_playlists.replace({});
    m_inbox.replace({});
    m_catalogTracks.clear();
    m_visibleTracks.clear();
    m_favoriteTracks.clear();
    m_trackIndex.clear();
    m_playlistValues.clear();
    m_query.clear();
    m_playlistId.clear();
    m_favoritesOnly = false;
    m_archived = false;
    m_error.clear();
    m_catalogError.clear();
    emit scopeChanged();
    emit filtersChanged();
    emit changed();
    // Account observers can be running inside a sync call. Dispose on the next event turn.
    QTimer::singleShot(0, this, [this] { m_reopenQueued = false; reopen(); });
}
void MobileLibrary::reopen()
{
    m_ready = false;
    m_sync.reset();
    if (m_catalog) {
        m_catalog->disconnect(this);
        m_catalog->cancelPendingOperations();
    }
    m_catalog.reset();
    m_coordinator.reset();
    m_core.reset();
    m_catalogBusy = false;
    m_catalogPermit = false;
    m_scope = desiredScope();
    m_userId = m_accounts->snapshot().serverId == m_serverId ? m_accounts->snapshot().userId : QString();
    if (m_scope.isEmpty()) { emit changed(); return; }

    const QString key = QString::fromLatin1(QCryptographicHash::hash(m_scope.toUtf8(), QCryptographicHash::Sha256).toHex());
    LibraryOpenOptions options;
    options.databasePath = QDir(m_databaseDirectory).filePath(QStringLiteral("profiles/%1/library.db").arg(key));
    // No desktop default roots, legacy migration or filesystem scanning on Android.
    m_core = std::make_unique<LibraryCore>();
    const auto result = m_core->open(options);
    if (!result.isReady()) { setError(result.message); return; }
    m_coordinator = std::make_unique<LibraryUserDataCoordinator>(m_core.get(), options.databasePath, m_userId);
    m_catalog = std::make_unique<LanCatalogClient>(m_connections);
    connect(m_catalog.get(), &LanCatalogClient::snapshotReady, this, [this](const RemoteCatalogSnapshot& value) {
        if (!isCurrent() || value.serverId != m_serverId) return;
        m_catalogBusy = false;
        m_catalogError.clear();
        const bool applied = m_core->applyRemoteSnapshot(value, &m_catalogError);
        reload();
        if (applied && m_sync) { m_catalogPermit = true; m_sync->synchronize(); }
    });
    connect(m_catalog.get(), &LanCatalogClient::revisionReady, this, [this](const RemoteCatalogRevision& value) {
        if (!isCurrent() || value.serverId != m_serverId) return;
        m_catalogBusy = false;
        m_catalogError.clear();
        const bool applied = m_core->applyRemoteRevision(value, &m_catalogError);
        reload();
        if (applied && m_sync) { m_catalogPermit = true; m_sync->synchronize(); }
    });
    connect(m_catalog.get(), &LanCatalogClient::failed, this, [this](const QString& id, const QString& error) {
        if (!isCurrent() || id != m_serverId) return;
        m_catalogBusy = false;
        m_catalogError = error;
        emit changed();
    });
    m_ready = true;
    if (!m_userId.isEmpty()) {
        m_sync = std::make_unique<UserDataSyncRuntime>(m_accounts, m_coordinator.get());
        m_sync->setSynchronizationPrerequisite([this] {
            if (!isCurrent()) return false;
            if (m_catalogPermit) { m_catalogPermit = false; return true; }
            fetchCatalog();
            return false;
        });
        m_sync->observe(this, [this] { if (isCurrent()) reload(); });
    }
    m_wasOnline = m_connections->requestContext(m_serverId).isValid();
    reload();
    if (m_wasOnline) fetchCatalog();
}
QVariantMap MobileLibrary::state() const
{
    const bool current = isCurrent();
    const bool online = m_connections->requestContext(m_serverId).isValid();
    const auto sync = current && m_sync ? m_sync->snapshot() : UserDataSyncSnapshot{};
    const QString error = !m_error.isEmpty() ? m_error : !m_catalogError.isEmpty() ? m_catalogError : sync.errorMessage;
    QString status;
    if (m_reopenQueued) status = QStringLiteral("正在打开资料库…");
    else if (!current) status = QStringLiteral("连接服务器后，曲库会出现在这里");
    else if (m_catalogBusy) status = QStringLiteral("正在更新曲库…");
    else if (sync.synchronizing) status = QStringLiteral("正在同步账户数据…");
    else if (!online) status = QStringLiteral("离线浏览 · 连接后可继续同步");
    else if (m_userId.isEmpty()) status = QStringLiteral("登录后可收藏音乐、管理歌单与查看消息");
    else if (sync.pendingCount > 0) status = QStringLiteral("%1 项更改等待同步").arg(sync.pendingCount);
    else status = QStringLiteral("曲库已就绪");
    return {{"ready", current}, {"canEdit", current && !m_userId.isEmpty()},
        {"signedIn", current && !m_userId.isEmpty()}, {"online", online},
        {"busy", m_reopenQueued || (current && (m_catalogBusy || sync.synchronizing))},
        {"status", status}, {"error", error}, {"pending", sync.pendingCount},
        {"unread", sync.unreadInboxCount}, {"count", m_tracks.rowCount()},
        {"playlistName", findPlaylist(m_playlistId).name}};
}
void MobileLibrary::setError(const QString& error) { m_error = error; emit changed(); }
bool MobileLibrary::mayEdit()
{
    if (isCurrent() && !m_userId.isEmpty() && m_sync) return true;
    setError(QStringLiteral("请先登录账户并等待资料库就绪"));
    return false;
}
bool MobileLibrary::finishEdit(bool success, const QString& error)
{
    if (!success) { setError(error.isEmpty() ? QStringLiteral("操作未完成，请重试") : error); return false; }
    m_error.clear();
    reload();
    if (m_sync && isCurrent()) m_sync->synchronize();
    return true;
}
void MobileLibrary::fetchCatalog()
{
    if (!isCurrent() || !m_catalog || m_catalogBusy || !m_connections->requestContext(m_serverId).isValid()) return;
    m_catalogBusy = true;
    m_catalogPermit = false;
    m_catalogError.clear();
    emit changed();
    QString error;
    const qint64 revision = m_core->remoteCatalogRevision(m_serverId, &error);
    if (!error.isEmpty() || revision <= 0) m_catalog->fetchSnapshot(m_serverId);
    else m_catalog->fetchChanges(m_serverId, revision);
}
void MobileLibrary::synchronize()
{
    m_error.clear();
    if (!isCurrent()) { scheduleReopen(); return; }
    fetchCatalog();
    if (m_sync) m_sync->synchronize();
    emit changed();
}
void MobileLibrary::reload()
{
    if (!isCurrent()) return;
    QString error;
    m_catalogTracks = m_core->tracks(LibraryView::Remote, &error);
    m_favoriteTracks = m_userId.isEmpty() ? QList<LibraryTrack>{} : m_core->tracks(LibraryView::Favorites, &error);
    m_trackIndex.clear();
    m_trackIndex.reserve(m_favoriteTracks.size() + m_catalogTracks.size());
    for (const auto& item : std::as_const(m_favoriteTracks)) m_trackIndex.insert(item.assetId, item);
    for (const auto& item : std::as_const(m_catalogTracks)) m_trackIndex.insert(item.assetId, item);
    m_playlistValues = m_userId.isEmpty() ? QList<LibraryPlaylist>{} : m_core->playlists(&error);
    QList<QVariantMap> rows;
    for (const auto& item : m_playlistValues)
        rows.append({{"id", item.playlistId}, {"name", item.name}, {"description", item.description}});
    m_playlists.replace(std::move(rows));
    if (!m_playlistId.isEmpty() && findPlaylist(m_playlistId).playlistId.isEmpty()) {
        m_playlistId.clear();
        emit filtersChanged();
    }
    if (!error.isEmpty()) m_error = error;
    projectTracks();
    projectInbox();
    emit changed();
}
LibraryPlaylist MobileLibrary::findPlaylist(const QString& id) const
{
    for (const auto& item : m_playlistValues) if (item.playlistId == id) return item;
    return {};
}
LibraryTrack MobileLibrary::findTrack(const QString& id) const
{
    return m_trackIndex.value(id);
}
LibraryTrack MobileLibrary::playbackTrack(const QString& id) const
{
    return isCurrent() ? findTrack(id) : LibraryTrack{};
}
QList<LibraryTrack> MobileLibrary::playbackTracks() const
{
    return isCurrent() ? m_visibleTracks : QList<LibraryTrack>{};
}
void MobileLibrary::projectTracks()
{
    if (!isCurrent()) return;
    QList<LibraryTrack> source = m_catalogTracks;
    QString error;
    if (!m_playlistId.isEmpty()) {
        source.clear();
        for (const auto& item : m_core->playlistItems(m_playlistId, &error)) {
            auto track = findTrack(item.assetId);
            if (track.assetId.isEmpty()) {
                track.assetId = item.assetId;
                track.title = item.title;
                track.artist = item.artist;
                track.album = item.album;
                track.durationMs = item.durationMs;
            }
            source.append(track);
        }
    } else if (m_favoritesOnly && !m_userId.isEmpty()) {
        source = m_favoriteTracks;
    }
    const QString query = m_query.trimmed();
    const bool online = m_connections->requestContext(m_serverId).isValid();
    QList<QVariantMap> rows;
    // The unfiltered playback queue can share the catalog's storage. A
    // non-const range iteration would detach and copy every LibraryTrack.
    if (query.isEmpty()) {
        m_visibleTracks = source;
        rows.reserve(source.size());
    } else {
        m_visibleTracks.clear();
    }
    for (const auto& item : std::as_const(source)) {
        if (!query.isEmpty() && !item.title.contains(query, Qt::CaseInsensitive)
            && !item.artist.contains(query, Qt::CaseInsensitive) && !item.album.contains(query, Qt::CaseInsensitive)) continue;
        if (!query.isEmpty()) m_visibleTracks.append(item);
        rows.append({{"id", item.assetId}, {"title", item.title}, {"artist", item.artist}, {"album", item.album},
            {"duration", durationText(item.durationMs)}, {"favorite", item.favorite},
            {"available", online && item.available}, {"known", !item.assetId.isEmpty() && m_trackIndex.contains(item.assetId)}});
    }
    m_tracks.replace(std::move(rows));
    if (!error.isEmpty()) m_error = error;
    emit changed();
}
void MobileLibrary::projectInbox()
{
    QList<QVariantMap> rows;
    if (isCurrent() && m_sync) {
        const auto messages = m_archived ? m_sync->archivedInbox() : m_sync->inbox();
        for (const auto& item : messages) rows.append(inboxRow(item));
    }
    m_inbox.replace(std::move(rows));
}
void MobileLibrary::setQuery(const QString& query)
{
    if (m_query == query) return;
    m_query = query;
    emit filtersChanged();
    projectTracks();
}
void MobileLibrary::setFavoritesOnly(bool value)
{
    if (m_favoritesOnly == value && m_playlistId.isEmpty()) return;
    m_favoritesOnly = value;
    m_playlistId.clear();
    emit filtersChanged();
    projectTracks();
}
void MobileLibrary::setPlaylistId(const QString& value)
{
    if (m_playlistId == value || (!value.isEmpty() && findPlaylist(value).playlistId.isEmpty())) return;
    m_playlistId = value;
    m_query.clear();
    m_favoritesOnly = false;
    emit filtersChanged();
    projectTracks();
}
void MobileLibrary::setArchived(bool value)
{
    if (m_archived == value) return;
    m_archived = value;
    emit filtersChanged();
    projectInbox();
}
bool MobileLibrary::setFavorite(const QString& mediaId, bool liked)
{
    if (!mayEdit()) return false;
    if (findTrack(mediaId).assetId.isEmpty()) { setError(QStringLiteral("歌曲不在当前曲库中，请先刷新曲库")); return false; }
    HostMediaTrack track;
    track.mediaId = mediaId;
    QString error;
    const bool success = m_coordinator->setFavorite(track, liked, &error);
    return finishEdit(success, error);
}
bool MobileLibrary::createPlaylist(const QString& name, const QString& description)
{
    if (!mayEdit()) return false;
    if (name.trimmed().isEmpty() || name.trimmed().size() > 128 || description.size() > 2000) {
        setError(QStringLiteral("歌单名称需为 1–128 字，描述不能超过 2000 字")); return false;
    }
    LibraryPlaylist playlist;
    // Keep compatibility with the desktop int-based bridge, without each new device starting at 1.
    do {
        playlist.playlistId = QString::number(QRandomGenerator::global()->bounded(1, std::numeric_limits<int>::max()));
    } while (!findPlaylist(playlist.playlistId).playlistId.isEmpty());
    playlist.name = name.trimmed();
    playlist.description = description.trimmed();
    QString error;
    const bool success = m_coordinator->createOrUpdatePlaylist(playlist, &error);
    return finishEdit(success, error);
}
bool MobileLibrary::renamePlaylist(const QString& id, const QString& name)
{
    if (!mayEdit()) return false;
    auto playlist = findPlaylist(id);
    if (playlist.playlistId.isEmpty() || name.trimmed().isEmpty() || name.trimmed().size() > 128) {
        setError(QStringLiteral("请选择有效歌单，名称需为 1–128 字")); return false;
    }
    playlist.name = name.trimmed();
    QString error;
    const bool success = m_coordinator->createOrUpdatePlaylist(playlist, &error);
    return finishEdit(success, error);
}
bool MobileLibrary::deletePlaylist(const QString& id)
{
    if (!mayEdit()) return false;
    if (findPlaylist(id).playlistId.isEmpty()) { setError(QStringLiteral("歌单已不存在")); return false; }
    QString error;
    const bool success = m_coordinator->deletePlaylist(id, &error);
    return finishEdit(success, error);
}
bool MobileLibrary::addToPlaylist(const QString& id, const QString& mediaId)
{
    if (!mayEdit()) return false;
    const auto track = findTrack(mediaId);
    if (findPlaylist(id).playlistId.isEmpty() || track.assetId.isEmpty()) {
        setError(QStringLiteral("歌曲或歌单已变化，请刷新后重试")); return false;
    }
    LibraryPlaylistItem item;
    item.assetId = track.assetId;
    item.entryId = track.entryId;
    item.title = track.title;
    item.artist = track.artist;
    item.album = track.album;
    item.sourceUrl = track.sourceUrl.toString();
    QString error;
    const bool success = m_coordinator->addPlaylistItem(id, item, &error);
    return finishEdit(success, error);
}
bool MobileLibrary::removeFromPlaylist(const QString& id, const QString& mediaId)
{
    if (!mayEdit()) return false;
    if (findPlaylist(id).playlistId.isEmpty()) { setError(QStringLiteral("歌单已不存在")); return false; }
    QString error;
    const bool success = m_coordinator->removePlaylistItem(id, mediaId, &error);
    return finishEdit(success, error);
}
QVariantMap MobileLibrary::messageDetails(const QString& id) const
{
    if (!isCurrent() || !m_sync) return {};
    for (const auto& item : m_sync->inbox()) if (item.messageId == id) return inboxRow(item, true);
    for (const auto& item : m_sync->archivedInbox()) if (item.messageId == id) return inboxRow(item, true);
    return {};
}
bool MobileLibrary::markRead(const QString& id)
{
    if (!mayEdit()) return false;
    QString error;
    const bool success = m_sync->markInboxRead(id, &error);
    if (!success) setError(error);
    else { m_error.clear(); reload(); }
    return success;
}
bool MobileLibrary::markAllRead()
{
    if (!mayEdit()) return false;
    QString error;
    const bool success = m_sync->markAllInboxRead(&error);
    if (!success) setError(error);
    else { m_error.clear(); reload(); }
    return success;
}
bool MobileLibrary::archiveMessage(const QString& id)
{
    if (!mayEdit()) return false;
    QString error;
    const bool success = m_sync->archiveInboxMessage(id, &error);
    if (!success) setError(error);
    else { m_error.clear(); reload(); }
    return success;
}
bool MobileLibrary::restoreMessage(const QString& id)
{
    if (!mayEdit()) return false;
    QString error;
    const bool success = m_sync->restoreInboxMessage(id, &error);
    if (!success) setError(error);
    else { m_error.clear(); reload(); }
    return success;
}
bool MobileLibrary::deleteMessage(const QString& id)
{
    if (!mayEdit()) return false;
    QString error;
    const bool success = m_sync->deleteInboxMessage(id, &error);
    if (!success) setError(error);
    else { m_error.clear(); reload(); }
    return success;
}
