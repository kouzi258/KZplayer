#ifndef LIBRARYCORE_H
#define LIBRARYCORE_H

#include "librarytypes.h"
#include "remotecatalogtypes.h"

#include <functional>

class LibraryCore final
{
public:
    LibraryCore();

    LibraryOpenResult open(const LibraryOpenOptions& options);
    bool isReady() const;
    bool isReadOnly() const { return m_readOnly; }
    QString databasePath() const;

    QList<LibraryTrack> tracks(
        LibraryView view,
        QString* errorMessage = nullptr) const;
    QList<LibraryRoot> roots(
        QString* errorMessage = nullptr) const;
    LibraryReconcileResult reconcileRoot(
        const QString& rootId,
        const std::function<bool()>& cancelled = {}) const;

    bool applyRemoteSnapshot(
        const RemoteCatalogSnapshot& snapshot,
        QString* errorMessage = nullptr) const;
    bool applyRemoteRevision(
        const RemoteCatalogRevision& revision,
        QString* errorMessage = nullptr) const;
    bool markRemoteServerOffline(
        const QString& serverId,
        QString* errorMessage = nullptr) const;
    qint64 remoteCatalogRevision(
        const QString& serverId,
        QString* errorMessage = nullptr) const;

    bool setFavorite(
        const QString& assetId,
        bool liked,
        QString* errorMessage = nullptr) const;
    bool recordPlayback(
        const LibraryPlaybackRecord& record,
        QString* errorMessage = nullptr) const;
    bool ignoreEntry(
        const QString& entryId,
        QString* errorMessage = nullptr) const;

    QList<LibraryPlaylist> playlists(
        QString* errorMessage = nullptr) const;
    QList<LibraryPlaylistItem> playlistItems(
        const QString& playlistId,
        QString* errorMessage = nullptr) const;
    bool createPlaylist(
        const QString& name,
        const QString& description,
        const QString& coverPath,
        QString* playlistId,
        QString* errorMessage = nullptr) const;
    bool renamePlaylist(
        const QString& playlistId,
        const QString& name,
        QString* errorMessage = nullptr) const;
    bool updatePlaylistDescription(
        const QString& playlistId,
        const QString& description,
        QString* errorMessage = nullptr) const;
    bool updatePlaylistCover(
        const QString& playlistId,
        const QString& coverPath,
        QString* errorMessage = nullptr) const;
    bool deletePlaylist(
        const QString& playlistId,
        QString* errorMessage = nullptr) const;
    bool addPlaylistItem(
        const QString& playlistId,
        const LibraryPlaylistItem& item,
        QString* errorMessage = nullptr) const;
    bool removePlaylistItem(
        const QString& playlistId,
        const QString& assetOrLegacyId,
        QString* errorMessage = nullptr) const;

    static QList<LibraryRootSpec> defaultRoots(
        const QString& applicationDirectory, bool portable = false);

private:
    QString m_databasePath;
    std::function<LibraryMediaMetadata(const QUrl&)> m_metadataReader;
    bool m_ready = false;
    bool m_readOnly = false;
};

#endif // LIBRARYCORE_H
