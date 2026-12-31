#ifndef LIBRARYUSERSYNCSTORE_H
#define LIBRARYUSERSYNCSTORE_H

#include "librarytypes.h"

enum class FavoriteWriteResult { Saved, Busy, Failed };

class LibraryUserSyncStore final
{
public:
    explicit LibraryUserSyncStore(QString databasePath);

    bool initialize(QString* errorMessage = nullptr) const;
    bool enqueue(const PendingUserMutation& mutation, QString* errorMessage = nullptr) const;
    QList<PendingUserMutation> pending(
        const QString& accountId,
        int limit,
        QString* errorMessage = nullptr,
        const QString& commandScope = {}) const;
    bool acknowledge(
        const QString& mutationId,
        qint64 revision,
        QString* errorMessage = nullptr) const;
    qint64 cursor(const QString& accountId, QString* errorMessage = nullptr) const;
    int pendingCount(const QString& accountId, QString* errorMessage = nullptr) const;
    QList<SyncedInboxMessage> inbox(
        const QString& accountId,
        QString* errorMessage = nullptr) const;
    QList<SyncedInboxMessage> archivedInbox(
        const QString& accountId,
        QString* errorMessage = nullptr) const;
    bool applyRemoteChanges(
        const QString& accountId,
        const QList<RemoteUserDataChange>& changes,
        qint64 cursor,
        bool resetProjection,
        QString* errorMessage = nullptr) const;
    bool replaceInboxMessages(
        const QString& accountId,
        const QList<SyncedInboxMessage>& messages,
        qint64 revision,
        QString* errorMessage = nullptr) const;
    bool setInboxState(
        const SyncedInboxMessage& message,
        const QString& accountId,
        qint64 baseRevision,
        QString* errorMessage = nullptr) const;

    bool setFavorite(
        const QString& assetId,
        bool liked,
        const QString& accountId,
        qint64 baseRevision,
        QString* errorMessage = nullptr) const;
    FavoriteWriteResult trySetFavorite(
        const QString& assetId, bool liked, const QString& accountId,
        qint64 baseRevision, QString* errorMessage = nullptr) const;
    bool setFavoriteDeviceOverride(
        const QString& assetId,
        const QString& accountId,
        bool visible,
        bool keepLocalFavorite,
        QString* errorMessage = nullptr) const;
    bool createOrUpdatePlaylist(
        const LibraryPlaylist& playlist,
        const QString& accountId,
        qint64 baseRevision,
        QString* errorMessage = nullptr) const;
    bool deletePlaylist(
        const QString& playlistId,
        const QString& accountId,
        qint64 baseRevision,
        QString* errorMessage = nullptr) const;
    bool addPlaylistItem(
        const QString& playlistId,
        const LibraryPlaylistItem& item,
        const QString& accountId,
        qint64 baseRevision,
        QString* errorMessage = nullptr) const;
    bool removePlaylistItem(
        const QString& playlistId,
        const QString& assetOrLegacyId,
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
    FavoriteWriteResult writeFavorite(
        const QString& assetId, bool liked, const QString& accountId,
        qint64 baseRevision, int lockTimeoutMs, QString* errorMessage) const;
    QList<SyncedInboxMessage> inboxByArchiveState(
        const QString& accountId, bool archived, QString* errorMessage) const;
    QString m_databasePath;
};

#endif // LIBRARYUSERSYNCSTORE_H
