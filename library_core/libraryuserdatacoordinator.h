#ifndef LIBRARYUSERDATACOORDINATOR_H
#define LIBRARYUSERDATACOORDINATOR_H

#include "libraryusersyncstore.h"
#include "interface/HostMediaTrack.h"

class LibraryCore;

class LibraryUserDataCoordinator final
{
public:
    LibraryUserDataCoordinator(
        LibraryCore* library,
        QString databasePath,
        QString accountId = {});

    void setAccountId(const QString& accountId);
    bool setFavorite(const HostMediaTrack& track, bool liked, QString* errorMessage = nullptr);
    bool createOrUpdatePlaylist(
        const LibraryPlaylist& playlist,
        QString* errorMessage = nullptr);
    bool recordPlayback(
        const LibraryPlaybackRecord& record,
        QString* errorMessage = nullptr);
    bool applyInboxState(
        const SyncedInboxMessage& message,
        QString* errorMessage = nullptr);
    QList<PendingUserMutation> pendingMutations(
        int limit,
        QString* errorMessage = nullptr) const;
    bool acknowledge(
        const QString& mutationId,
        qint64 revision,
        QString* errorMessage = nullptr);

private:
    LibraryCore* m_library = nullptr;
    LibraryUserSyncStore m_store;
    QString m_accountId;
};

#endif // LIBRARYUSERDATACOORDINATOR_H
