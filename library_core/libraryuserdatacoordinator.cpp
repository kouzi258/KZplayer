#include "libraryuserdatacoordinator.h"

#include "librarycore.h"

#include <utility>

LibraryUserDataCoordinator::LibraryUserDataCoordinator(
    LibraryCore* library,
    QString databasePath,
    QString accountId)
    : m_library(library)
    , m_store(std::move(databasePath))
    , m_accountId(std::move(accountId))
{
}

void LibraryUserDataCoordinator::setAccountId(const QString& accountId)
{
    m_accountId = accountId.trimmed();
}

QString LibraryUserDataCoordinator::accountId() const
{
    return m_accountId;
}

bool LibraryUserDataCoordinator::setFavorite(
    const HostMediaTrack& track,
    bool liked,
    QString* errorMessage)
{
    if (!m_library || !m_library->isReady())
    {
        if (errorMessage) *errorMessage = QStringLiteral("LibraryCore 未就绪");
        return false;
    }
    return m_store.setFavorite(track.mediaId, liked, m_accountId, 0, errorMessage);
}

FavoriteWriteResult LibraryUserDataCoordinator::trySetFavorite(
    const HostMediaTrack& track, bool liked, QString* errorMessage)
{
    if (!m_library || !m_library->isReady())
    {
        if (errorMessage) *errorMessage = QStringLiteral("LibraryCore 未就绪");
        return FavoriteWriteResult::Failed;
    }
    return m_store.trySetFavorite(track.mediaId, liked, m_accountId, 0, errorMessage);
}

bool LibraryUserDataCoordinator::keepFavoriteOnDevice(
    const QString& mediaId,
    QString* errorMessage)
{
    return m_store.setFavoriteDeviceOverride(
        mediaId, m_accountId, true, true, errorMessage);
}

bool LibraryUserDataCoordinator::hideFavoriteOnDevice(
    const QString& mediaId,
    QString* errorMessage)
{
    return m_store.setFavoriteDeviceOverride(
        mediaId, m_accountId, false, false, errorMessage);
}

bool LibraryUserDataCoordinator::createOrUpdatePlaylist(
    const LibraryPlaylist& playlist,
    QString* errorMessage)
{
    return m_store.createOrUpdatePlaylist(playlist, m_accountId, 0, errorMessage);
}

bool LibraryUserDataCoordinator::createPlaylist(
    const QString& name,
    const QString& description,
    const QString& coverPath,
    QString* playlistId,
    QString* errorMessage)
{
    if (!m_library || !m_library->isReady() || name.trimmed().isEmpty())
    {
        if (errorMessage) *errorMessage = QStringLiteral("歌单参数或资料库状态无效");
        return false;
    }
    qint64 nextId = 1;
    for (const LibraryPlaylist& existing : m_library->playlists(errorMessage))
    {
        bool ok = false;
        const qint64 numeric = existing.playlistId.toLongLong(&ok);
        if (ok) nextId = qMax(nextId, numeric + 1);
    }
    LibraryPlaylist playlist;
    playlist.playlistId = QString::number(nextId);
    playlist.name = name.trimmed();
    playlist.description = description.trimmed();
    playlist.coverPath = coverPath.trimmed();
    if (!createOrUpdatePlaylist(playlist, errorMessage)) return false;
    if (playlistId) *playlistId = playlist.playlistId;
    return true;
}

bool LibraryUserDataCoordinator::updatePlaylist(
    const QString& playlistId,
    const QString& name,
    const QString& description,
    const QString& coverPath,
    QString* errorMessage)
{
    LibraryPlaylist playlist;
    playlist.playlistId = playlistId;
    playlist.name = name;
    playlist.description = description;
    playlist.coverPath = coverPath;
    return createOrUpdatePlaylist(playlist, errorMessage);
}

bool LibraryUserDataCoordinator::deletePlaylist(
    const QString& playlistId,
    QString* errorMessage)
{
    return m_store.deletePlaylist(playlistId, m_accountId, 0, errorMessage);
}

bool LibraryUserDataCoordinator::addPlaylistItem(
    const QString& playlistId,
    const LibraryPlaylistItem& item,
    QString* errorMessage)
{
    return m_store.addPlaylistItem(playlistId, item, m_accountId, 0, errorMessage);
}

bool LibraryUserDataCoordinator::removePlaylistItem(
    const QString& playlistId,
    const QString& assetOrLegacyId,
    QString* errorMessage)
{
    return m_store.removePlaylistItem(
        playlistId, assetOrLegacyId, m_accountId, 0, errorMessage);
}

bool LibraryUserDataCoordinator::recordPlayback(
    const LibraryPlaybackRecord& record,
    QString* errorMessage)
{
    if (!m_library || !m_library->isReady())
    {
        if (errorMessage) *errorMessage = QStringLiteral("LibraryCore 未就绪");
        return false;
    }
    return m_store.recordPlayback(record, m_accountId, 0, errorMessage);
}

bool LibraryUserDataCoordinator::applyInboxState(
    const SyncedInboxMessage& message,
    QString* errorMessage)
{
    return m_store.applyInboxState(message, errorMessage);
}

QList<PendingUserMutation> LibraryUserDataCoordinator::pendingMutations(
    int limit,
    QString* errorMessage,
    const QString& commandScope) const
{
    return m_store.pending(m_accountId, limit, errorMessage, commandScope);
}

bool LibraryUserDataCoordinator::acknowledge(
    const QString& mutationId,
    qint64 revision,
    QString* errorMessage)
{
    return m_store.acknowledge(mutationId, revision, errorMessage);
}

qint64 LibraryUserDataCoordinator::cursor(QString* errorMessage) const
{
    return m_store.cursor(m_accountId, errorMessage);
}

int LibraryUserDataCoordinator::pendingCount(QString* errorMessage) const
{
    return m_store.pendingCount(m_accountId, errorMessage);
}

QList<SyncedInboxMessage> LibraryUserDataCoordinator::inbox(QString* errorMessage) const
{
    return m_store.inbox(m_accountId, errorMessage);
}

QList<SyncedInboxMessage> LibraryUserDataCoordinator::archivedInbox(QString* errorMessage) const
{
    return m_store.archivedInbox(m_accountId, errorMessage);
}

bool LibraryUserDataCoordinator::applyRemoteChanges(
    const QList<RemoteUserDataChange>& changes,
    qint64 cursorRevision,
    bool resetProjection,
    QString* errorMessage)
{
    return m_store.applyRemoteChanges(
        m_accountId, changes, cursorRevision, resetProjection, errorMessage);
}

bool LibraryUserDataCoordinator::replaceInboxMessages(
    const QList<SyncedInboxMessage>& messages,
    qint64 revision,
    QString* errorMessage)
{
    return m_store.replaceInboxMessages(m_accountId, messages, revision, errorMessage);
}

bool LibraryUserDataCoordinator::setInboxState(
    const SyncedInboxMessage& message,
    QString* errorMessage)
{
    return m_store.setInboxState(message, m_accountId, message.revision, errorMessage);
}
