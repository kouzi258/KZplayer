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
    QString accountId() const;
    bool setFavorite(const HostMediaTrack& track, bool liked, QString* errorMessage = nullptr);
    FavoriteWriteResult trySetFavorite(
        const HostMediaTrack& track, bool liked, QString* errorMessage = nullptr);
    bool keepFavoriteOnDevice(const QString& mediaId, QString* errorMessage = nullptr);
    bool hideFavoriteOnDevice(const QString& mediaId, QString* errorMessage = nullptr);
    bool createOrUpdatePlaylist(
        const LibraryPlaylist& playlist,
        QString* errorMessage = nullptr);
    bool createPlaylist(
        const QString& name,
        const QString& description,
        const QString& coverPath,
        QString* playlistId,
        QString* errorMessage = nullptr);
    bool updatePlaylist(
        const QString& playlistId,
        const QString& name,
        const QString& description,
        const QString& coverPath,
        QString* errorMessage = nullptr);
    bool deletePlaylist(
        const QString& playlistId,
        QString* errorMessage = nullptr);
    bool addPlaylistItem(
        const QString& playlistId,
        const LibraryPlaylistItem& item,
        QString* errorMessage = nullptr);
    bool removePlaylistItem(
        const QString& playlistId,
        const QString& assetOrLegacyId,
        QString* errorMessage = nullptr);
    bool recordPlayback(
        const LibraryPlaybackRecord& record,
        QString* errorMessage = nullptr);
    bool applyInboxState(
        const SyncedInboxMessage& message,
        QString* errorMessage = nullptr);
    QList<PendingUserMutation> pendingMutations(
        int limit,
        QString* errorMessage = nullptr,
        const QString& commandScope = {}) const;
    bool acknowledge(
        const QString& mutationId,
        qint64 revision,
        QString* errorMessage = nullptr);
    qint64 cursor(QString* errorMessage = nullptr) const;
    int pendingCount(QString* errorMessage = nullptr) const;
    QList<SyncedInboxMessage> inbox(QString* errorMessage = nullptr) const;
    QList<SyncedInboxMessage> archivedInbox(QString* errorMessage = nullptr) const;
    bool applyRemoteChanges(
        const QList<RemoteUserDataChange>& changes,
        qint64 cursorRevision,
        bool resetProjection,
        QString* errorMessage = nullptr);
    bool replaceInboxMessages(
        const QList<SyncedInboxMessage>& messages,
        qint64 revision,
        QString* errorMessage = nullptr);
    bool setInboxState(
        const SyncedInboxMessage& message,
        QString* errorMessage = nullptr);

private:
    LibraryCore* m_library = nullptr;
    LibraryUserSyncStore m_store;
    QString m_accountId;
};

#endif // LIBRARYUSERDATACOORDINATOR_H
