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

bool LibraryUserDataCoordinator::createOrUpdatePlaylist(
    const LibraryPlaylist& playlist,
    QString* errorMessage)
{
    return m_store.createOrUpdatePlaylist(playlist, m_accountId, 0, errorMessage);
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
    QString* errorMessage) const
{
    return m_store.pending(m_accountId, limit, errorMessage);
}

bool LibraryUserDataCoordinator::acknowledge(
    const QString& mutationId,
    qint64 revision,
    QString* errorMessage)
{
    return m_store.acknowledge(mutationId, revision, errorMessage);
}
