#ifndef LIBRARYUSERSYNCSTORE_H
#define LIBRARYUSERSYNCSTORE_H

#include "librarytypes.h"

class LibraryUserSyncStore final
{
public:
    explicit LibraryUserSyncStore(QString databasePath);

    bool initialize(QString* errorMessage = nullptr) const;
    bool enqueue(const PendingUserMutation& mutation, QString* errorMessage = nullptr) const;
    QList<PendingUserMutation> pending(
        const QString& accountId,
        int limit,
        QString* errorMessage = nullptr) const;
    bool acknowledge(
        const QString& mutationId,
        qint64 revision,
        QString* errorMessage = nullptr) const;

    bool setFavorite(
        const QString& assetId,
        bool liked,
        const QString& accountId,
        qint64 baseRevision,
        QString* errorMessage = nullptr) const;
    bool createOrUpdatePlaylist(
        const LibraryPlaylist& playlist,
        const QString& accountId,
        qint64 baseRevision,
        QString* errorMessage = nullptr) const;
    bool recordPlayback(
        const LibraryPlaybackRecord& record,
        const QString& accountId,
        qint64 baseRevision,
        QString* errorMessage = nullptr) const;
    bool applyInboxState(
        const SyncedInboxMessage& message,
        QString* errorMessage = nullptr) const;

private:
    QString m_databasePath;
};

#endif // LIBRARYUSERSYNCSTORE_H
