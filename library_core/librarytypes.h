#ifndef LIBRARYTYPES_H
#define LIBRARYTYPES_H

#include "interface/AccountSyncTypes.h"

#include <QDateTime>
#include <QList>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>

enum class LibraryRootKind
{
    Managed,
    Reference,
    Removable,
    Remote
};

enum class LibraryView
{
    Local,
    Remote,
    Favorites,
    Recent
};

enum class LibraryOpenStatus
{
    Ready,
    Failed
};

enum class UserSyncState
{
    LocalOnly,
    Pending,
    Synced,
    Conflict,
    Failed
};

struct PendingUserMutation
{
    QString mutationId;
    QString accountId;
    QString entityType;
    QString entityId;
    qint64 baseRevision = 0;
    QJsonObject payload;
};

struct RemoteUserDataChange
{
    QString entityType;
    QString entityId;
    qint64 revision = 0;
    QJsonObject payload;
};

struct LibraryRootSpec
{
    QString rootId;
    QString path;
    LibraryRootKind kind = LibraryRootKind::Reference;
    bool recursive = true;
};

struct LibraryRoot
{
    QString rootId;
    QString path;
    LibraryRootKind kind = LibraryRootKind::Reference;
    bool recursive = true;
    bool available = false;
    QDateTime lastScannedAt;
    QString serverId;
    qint64 catalogRevision = 0;
    int protocolVersion = 0;
};

struct LibraryMediaMetadata
{
    QString title;
    QString artist;
    QString album;
    qint64 durationMs = 0;
};

struct LibraryTrack
{
    QString assetId;
    QString entryId;
    QString legacyId;
    QString title;
    QString artist;
    QString album;
    QUrl sourceUrl;
    QUrl downloadUrl;
    QString coverUrl;
    QString lyricUrl;
    QString quality;
    QString contentType;
    QString etag;
    QString lastModified;
    QString versionTag;
    QString contentHash;
    QString requestContextId;
    qint64 durationMs = 0;
    qint64 fileSize = -1;
    bool acceptsRanges = false;
    bool favorite = false;
    bool available = false;
    bool hasLocalSource = false;
    bool hasServerSource = false;
    bool downloadComplete = false;
    QString favoriteSyncState = QStringLiteral("local_only");
    QDateTime playedAt;
};

struct LibraryPlaybackRecord
{
    QString assetId;
    QString entryId;
    QString title;
    QString artist;
    QString album;
    QUrl sourceUrl;
    QString coverUrl;
    QString lyricUrl;
    qint64 durationMs = 0;
    qint64 positionMs = 0;
};

struct LibraryPlaylist
{
    QString playlistId;
    QString name;
    QString description;
    QString coverPath;
    QString createdAt;
    QString updatedAt;
};

struct LibraryPlaylistItem
{
    QString itemId;
    QString playlistId;
    QString entryId;
    QString assetId;
    QString title;
    QString artist;
    QString album;
    QString sourceUrl;
    QString coverUrl;
    QString lyricUrl;
    QString downloadUrl;
    QString quality;
    QString requestContextId;
    qint64 durationMs = 0;
    int position = 0;
    QString addedAt;
    QString versionTag;
    QString contentType;
    qint64 fileSize = -1;
};

struct LibraryOpenOptions
{
    QString databasePath;
    QList<LibraryRootSpec> roots;
    QStringList legacyDatabasePaths;
    QStringList legacyPlaylistDatabasePaths;
    std::function<LibraryMediaMetadata(const QUrl&)> metadataReader;
    bool readOnly = false;
};

struct LibraryOpenResult
{
    LibraryOpenStatus status = LibraryOpenStatus::Failed;
    QString message;
    QStringList diagnostics;

    bool isReady() const
    {
        return status == LibraryOpenStatus::Ready;
    }
};

struct LibraryReconcileResult
{
    QString rootId;
    int discovered = 0;
    int inserted = 0;
    int moved = 0;
    int changed = 0;
    int offline = 0;
    int ignored = 0;
    bool cancelled = false;
    QStringList errors;

    bool succeeded() const
    {
        return !cancelled && errors.isEmpty();
    }
};

#endif // LIBRARYTYPES_H
