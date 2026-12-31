#include "library_core/librarycore.h"
#include "library_core/remotecatalogprojection.h"

#include <QDir>
#include <QElapsedTimer>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <algorithm>

namespace
{
RemoteCatalogEntry entry(
    const QString& mediaId,
    const QString& versionTag = QStringLiteral("v1"))
{
    RemoteCatalogEntry value;
    value.mediaId = mediaId;
    value.versionTag = versionTag;
    value.title = QStringLiteral("Song %1").arg(mediaId);
    value.artist = QStringLiteral("Artist");
    value.album = QStringLiteral("Album");
    value.streamUrl = QUrl(QStringLiteral("https://musicbox.local/media/stream/%1").arg(mediaId));
    value.downloadUrl = QUrl(QStringLiteral("https://musicbox.local/media/download/%1").arg(mediaId));
    value.durationMs = 123000;
    value.fileSize = 4096;
    value.contentType = QStringLiteral("audio/mpeg");
    value.etag = QStringLiteral("\"%1\"").arg(versionTag);
    value.lastModified = QStringLiteral("Wed, 28 Aug 2026 00:00:00 GMT");
    return value;
}

RemoteCatalogSnapshot snapshot(qint64 revision)
{
    RemoteCatalogSnapshot value;
    value.serverId = QStringLiteral("server-a");
    value.displayName = QStringLiteral("Living Room");
    value.protocolVersion = 1;
    value.revision = revision;
    value.entries = {entry(QStringLiteral("one")), entry(QStringLiteral("two"))};
    return value;
}

int scalarCount(const QString& databasePath, const QString& table)
{
    const QString connectionName = QStringLiteral("RemoteProjection_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    int count = -1;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(databasePath);
        if (database.open())
        {
            QSqlQuery query(database);
            if (query.exec(QStringLiteral("SELECT COUNT(*) FROM %1").arg(table))
                && query.next())
            {
                count = query.value(0).toInt();
            }
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return count;
}

bool createVersionOneDatabase(const QString& databasePath)
{
    const QString connectionName = QStringLiteral("RemoteProjectionV1_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    bool result = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(databasePath);
        if (database.open())
        {
            QSqlQuery query(database);
            result = query.exec(QStringLiteral(
                "CREATE TABLE library_schema(singleton_id INTEGER PRIMARY KEY,"
                "version INTEGER NOT NULL,updated_at TEXT NOT NULL)"))
                && query.exec(QStringLiteral(
                    "INSERT INTO library_schema VALUES(1,1,'2026-01-01T00:00:00Z')"))
                && query.exec(QStringLiteral(
                    "CREATE TABLE library_roots("
                    "root_id TEXT PRIMARY KEY,path TEXT NOT NULL UNIQUE,kind TEXT NOT NULL,"
                    "recursive INTEGER NOT NULL DEFAULT 1,state TEXT NOT NULL DEFAULT 'available',"
                    "last_scanned_at TEXT,created_at TEXT NOT NULL,updated_at TEXT NOT NULL)"))
                && query.exec(QStringLiteral(
                    "CREATE TABLE library_entries("
                    "entry_id TEXT PRIMARY KEY,asset_id TEXT NOT NULL,root_id TEXT,"
                    "relative_path TEXT,source_url TEXT NOT NULL,source_kind TEXT NOT NULL,"
                    "state TEXT NOT NULL,file_size INTEGER NOT NULL DEFAULT 0,"
                    "modified_ms INTEGER NOT NULL DEFAULT 0,observed_fingerprint TEXT NOT NULL,"
                    "last_seen_at TEXT,created_at TEXT NOT NULL,updated_at TEXT NOT NULL,"
                    "UNIQUE(root_id,relative_path))"));
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return result;
}

bool schemaHasColumn(
    const QString& databasePath,
    const QString& table,
    const QString& column)
{
    const QString connectionName = QStringLiteral("RemoteProjectionSchema_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    bool found = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(databasePath);
        if (database.open())
        {
            QSqlQuery query(database);
            if (query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table)))
            {
                while (query.next())
                {
                    found = found || query.value(1).toString() == column;
                }
            }
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return found;
}
}

class RemoteCatalogProjectionTest final : public QObject
{
    Q_OBJECT

private slots:
    void snapshotIsStableAndIdempotent();
    void largeSnapshotReusesStatements();
    void upgradesVersionOneSchemaInPlace();
    void revisionIsAtomicAndRequiresCommittedBase();
    void tombstonePreservesUserDataAndOfflineProjection();
};

void RemoteCatalogProjectionTest::largeSnapshotReusesStatements()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    LibraryOpenOptions options;
    options.databasePath = temporary.filePath(QStringLiteral("bulk.db"));
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    RemoteCatalogProjection projection(&library);
    auto batch = snapshot(3);
    batch.entries.clear();
    for (int i = 0; i < 3000; ++i) {
        auto track = entry(QString::number(i));
        track.contentHash = QString::number(i + 1, 16).rightJustified(64, QLatin1Char('0'));
        batch.entries.append(track);
    }
    QElapsedTimer clock;
    clock.start();
    QVERIFY(projection.applySnapshot(batch));
    const auto elapsed = clock.restart();
    QVERIFY(projection.applySnapshot(batch));
    qInfo() << "3000 tracks, import/replay (ms)" << elapsed << clock.elapsed();
    QCOMPARE(library.tracks(LibraryView::Remote).size(), 3000);
    QCOMPARE(projection.storedRevision(batch.serverId), 3);
}

void RemoteCatalogProjectionTest::snapshotIsStableAndIdempotent()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    LibraryCore library;
    QVERIFY2(library.open(options).isReady(), "LibraryCore open failed");
    RemoteCatalogProjection projection(&library);

    QVERIFY(projection.applySnapshot(snapshot(7)));
    QCOMPARE(projection.storedRevision(QStringLiteral("server-a")), 7);
    const QList<LibraryTrack> first = library.tracks(LibraryView::Remote);
    QCOMPARE(first.size(), 2);
    QVERIFY(first.constFirst().available);
    QCOMPARE(first.constFirst().requestContextId, QStringLiteral("server-a"));
    QVERIFY(first.constFirst().downloadUrl.isValid());
    const QString firstEntryId = first.constFirst().entryId;
    const QString firstAssetId = first.constFirst().assetId;

    QVERIFY(projection.applySnapshot(snapshot(7)));
    const QList<LibraryTrack> second = library.tracks(LibraryView::Remote);
    QCOMPARE(second.size(), 2);
    QCOMPARE(second.constFirst().entryId, firstEntryId);
    QCOMPARE(second.constFirst().assetId, firstAssetId);
    QCOMPARE(scalarCount(databasePath, QStringLiteral("library_roots")), 1);
    QCOMPARE(scalarCount(databasePath, QStringLiteral("library_entries")), 2);
    QCOMPARE(scalarCount(databasePath, QStringLiteral("media_assets")), 2);

    QVERIFY(library.setFavorite(firstAssetId, true));
    RemoteCatalogRevision versionUpdate;
    versionUpdate.serverId = QStringLiteral("server-a");
    versionUpdate.protocolVersion = 1;
    versionUpdate.baseRevision = 7;
    versionUpdate.targetRevision = 8;
    RemoteCatalogChange update;
    update.kind = RemoteCatalogChangeKind::Upsert;
    update.mediaId = QStringLiteral("one");
    update.versionTag = QStringLiteral("v2");
    update.entry = entry(update.mediaId, update.versionTag);
    versionUpdate.changes = {update};
    QVERIFY(projection.applyRevision(versionUpdate));
    const QList<LibraryTrack> updated = library.tracks(LibraryView::Remote);
    const auto updatedOne = std::find_if(
        updated.cbegin(), updated.cend(), [](const LibraryTrack& track) {
            return track.legacyId == QStringLiteral("one");
        });
    QVERIFY(updatedOne != updated.cend());
    QCOMPARE(updatedOne->entryId, firstEntryId);
    QVERIFY(updatedOne->assetId != firstAssetId);
    QCOMPARE(updatedOne->versionTag, QStringLiteral("v2"));
    const QList<LibraryTrack> favorites = library.tracks(LibraryView::Favorites);
    QVERIFY(std::any_of(
        favorites.cbegin(), favorites.cend(), [&](const LibraryTrack& track) {
            return track.assetId == updatedOne->assetId;
        }));
}

void RemoteCatalogProjectionTest::upgradesVersionOneSchemaInPlace()
{
    QTemporaryDir temporary;
    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    QVERIFY(createVersionOneDatabase(databasePath));
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    LibraryCore library;
    QVERIFY2(library.open(options).isReady(), "v1 schema migration failed");
    QVERIFY(schemaHasColumn(databasePath, QStringLiteral("library_roots"),
                            QStringLiteral("catalog_revision")));
    QVERIFY(schemaHasColumn(databasePath, QStringLiteral("library_entries"),
                            QStringLiteral("accepts_ranges")));
}

void RemoteCatalogProjectionTest::revisionIsAtomicAndRequiresCommittedBase()
{
    QTemporaryDir temporary;
    LibraryOpenOptions options;
    options.databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    RemoteCatalogProjection projection(&library);
    QVERIFY(projection.applySnapshot(snapshot(7)));

    RemoteCatalogRevision invalid;
    invalid.serverId = QStringLiteral("server-a");
    invalid.protocolVersion = 1;
    invalid.baseRevision = 7;
    invalid.targetRevision = 8;
    RemoteCatalogChange good;
    good.kind = RemoteCatalogChangeKind::Upsert;
    good.mediaId = QStringLiteral("three");
    good.versionTag = QStringLiteral("v1");
    good.entry = entry(good.mediaId);
    RemoteCatalogChange bad = good;
    bad.mediaId = QStringLiteral("broken");
    invalid.changes = {good, bad};
    QVERIFY(!projection.applyRevision(invalid));
    QCOMPARE(projection.storedRevision(QStringLiteral("server-a")), 7);
    QCOMPARE(library.tracks(LibraryView::Remote).size(), 2);

    RemoteCatalogRevision valid = invalid;
    valid.changes = {good};
    QVERIFY(projection.applyRevision(valid));
    QCOMPARE(projection.storedRevision(QStringLiteral("server-a")), 8);
    QCOMPARE(library.tracks(LibraryView::Remote).size(), 3);

    valid.baseRevision = 7;
    valid.targetRevision = 9;
    QVERIFY(!projection.applyRevision(valid));
    QCOMPARE(projection.storedRevision(QStringLiteral("server-a")), 8);
}

void RemoteCatalogProjectionTest::tombstonePreservesUserDataAndOfflineProjection()
{
    QTemporaryDir temporary;
    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    RemoteCatalogProjection projection(&library);
    QVERIFY(projection.applySnapshot(snapshot(2)));
    const LibraryTrack original = library.tracks(LibraryView::Remote).constFirst();
    QVERIFY(library.setFavorite(original.assetId, true));
    QString playlistId;
    QVERIFY(library.createPlaylist(QStringLiteral("Remote"), {}, {}, &playlistId));
    LibraryPlaylistItem item;
    item.assetId = original.assetId;
    item.entryId = original.entryId;
    item.title = original.title;
    item.artist = original.artist;
    item.album = original.album;
    item.sourceUrl = original.sourceUrl.toString(QUrl::FullyEncoded);
    QVERIFY(library.addPlaylistItem(playlistId, item));
    LibraryPlaybackRecord playback;
    playback.assetId = original.assetId;
    playback.entryId = original.entryId;
    playback.title = original.title;
    playback.artist = original.artist;
    playback.album = original.album;
    playback.sourceUrl = original.sourceUrl;
    QVERIFY(library.recordPlayback(playback));

    RemoteCatalogRevision removal;
    removal.serverId = QStringLiteral("server-a");
    removal.protocolVersion = 1;
    removal.baseRevision = 2;
    removal.targetRevision = 3;
    RemoteCatalogChange change;
    change.kind = RemoteCatalogChangeKind::Remove;
    change.mediaId = original.legacyId;
    change.versionTag = original.versionTag;
    removal.changes = {change};
    QVERIFY(projection.applyRevision(removal));
    QCOMPARE(library.tracks(LibraryView::Remote).size(), 1);
    QCOMPARE(library.playlistItems(playlistId).size(), 1);
    QCOMPARE(library.tracks(LibraryView::Recent).size(), 1);
    QVERIFY(!library.tracks(LibraryView::Favorites).isEmpty());

    QVERIFY(projection.markServerOffline(QStringLiteral("server-a")));
    const QList<LibraryTrack> offline = library.tracks(LibraryView::Remote);
    QCOMPARE(offline.size(), 1);
    QVERIFY(!offline.constFirst().available);
    QCOMPARE(projection.storedRevision(QStringLiteral("server-a")), 3);

    auto other = snapshot(5);
    other.serverId = QStringLiteral("server-b");
    QVERIFY(projection.applySnapshot(other));
    QVERIFY(projection.markServerOffline(other.serverId));
    RemoteCatalogRevision reconnect;
    reconnect.serverId = removal.serverId;
    reconnect.protocolVersion = 1;
    reconnect.baseRevision = reconnect.targetRevision = 3;
    QVERIFY(projection.applyRevision(reconnect));
    const auto restored = library.tracks(LibraryView::Remote);
    QCOMPARE(restored.size(), 3);
    for (const auto& track : restored)
        QCOMPARE(track.available, track.requestContextId == reconnect.serverId);
    QCOMPARE(library.playlistItems(playlistId).size(), 1);
}

QTEST_GUILESS_MAIN(RemoteCatalogProjectionTest)
#include "tst_remotecatalogprojection.moc"
