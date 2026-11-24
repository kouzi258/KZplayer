#pragma once

#include "mobilelistmodel.h"
#include "library_core/librarytypes.h"
#include <QHash>
#include <memory>

class AccountSessionRuntime;
class ILanConnectionService;
class LanCatalogClient;
class LibraryCore;
class LibraryUserDataCoordinator;
class UserDataSyncRuntime;

// Mobile composition boundary; business rules, TLS and outbox belong to the shared cores.
class MobileLibrary final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* tracks READ tracks CONSTANT)
    Q_PROPERTY(QAbstractItemModel* playlists READ playlists CONSTANT)
    Q_PROPERTY(QAbstractItemModel* inbox READ inbox CONSTANT)
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY filtersChanged)
    Q_PROPERTY(bool favoritesOnly READ favoritesOnly WRITE setFavoritesOnly NOTIFY filtersChanged)
    Q_PROPERTY(QString playlistId READ playlistId WRITE setPlaylistId NOTIFY filtersChanged)
    Q_PROPERTY(bool archived READ archived WRITE setArchived NOTIFY filtersChanged)
public:
    MobileLibrary(const QString& databaseDirectory, ILanConnectionService* connections,
                  AccountSessionRuntime* accounts, QObject* parent = nullptr);
    ~MobileLibrary() override;
    void setServer(const QString& serverId);
    QAbstractItemModel* tracks() { return &m_tracks; }
    QAbstractItemModel* playlists() { return &m_playlists; }
    QAbstractItemModel* inbox() { return &m_inbox; }
    QVariantMap state() const;
    LibraryTrack playbackTrack(const QString& id) const;
    QList<LibraryTrack> playbackTracks() const;
    QString query() const { return m_query; }
    void setQuery(const QString& query);
    bool favoritesOnly() const { return m_favoritesOnly; }
    void setFavoritesOnly(bool value);
    QString playlistId() const { return m_playlistId; }
    void setPlaylistId(const QString& value);
    bool archived() const { return m_archived; }
    void setArchived(bool value);

    Q_INVOKABLE void synchronize();
    Q_INVOKABLE bool setFavorite(const QString& mediaId, bool liked);
    Q_INVOKABLE bool createPlaylist(const QString& name, const QString& description);
    Q_INVOKABLE bool renamePlaylist(const QString& id, const QString& name);
    Q_INVOKABLE bool deletePlaylist(const QString& id);
    Q_INVOKABLE bool addToPlaylist(const QString& id, const QString& mediaId);
    Q_INVOKABLE bool removeFromPlaylist(const QString& id, const QString& mediaId);
    Q_INVOKABLE bool markRead(const QString& id);
    Q_INVOKABLE bool markAllRead();
    Q_INVOKABLE bool archiveMessage(const QString& id);
    Q_INVOKABLE bool restoreMessage(const QString& id);
    Q_INVOKABLE bool deleteMessage(const QString& id);
    Q_INVOKABLE QVariantMap messageDetails(const QString& id) const;
signals:
    void changed();
    void filtersChanged();
    void scopeChanged();
private:
    QString desiredScope() const;
    bool isCurrent() const;
    bool mayEdit();
    bool finishEdit(bool success, const QString& error);
    void scheduleReopen();
    void reopen();
    void reload();
    void projectTracks();
    void projectInbox();
    void fetchCatalog();
    void setError(const QString& error);
    LibraryPlaylist findPlaylist(const QString& id) const;
    LibraryTrack findTrack(const QString& id) const;

    QString m_databaseDirectory;
    ILanConnectionService* m_connections;
    AccountSessionRuntime* m_accounts;
    std::unique_ptr<LibraryCore> m_core;
    std::unique_ptr<LibraryUserDataCoordinator> m_coordinator;
    std::unique_ptr<LanCatalogClient> m_catalog;
    std::unique_ptr<UserDataSyncRuntime> m_sync;
    MobileListModel m_tracks, m_playlists, m_inbox;
    QList<LibraryTrack> m_catalogTracks;
    QList<LibraryTrack> m_visibleTracks;
    QList<LibraryTrack> m_favoriteTracks;
    QHash<QString, LibraryTrack> m_trackIndex;
    QList<LibraryPlaylist> m_playlistValues;
    QString m_serverId, m_scope, m_userId;
    QString m_query, m_playlistId, m_error, m_catalogError;
    bool m_favoritesOnly = false;
    bool m_archived = false;
    bool m_ready = false;
    bool m_reopenQueued = false;
    bool m_catalogBusy = false;
    bool m_catalogPermit = false;
    bool m_wasOnline = false;
};
