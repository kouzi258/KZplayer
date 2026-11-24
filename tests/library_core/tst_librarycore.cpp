#include "library_core/librarycore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

namespace
{
bool writeFile(const QString& path, const QByteArray& content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(content) == content.size();
}

LibraryOpenOptions optionsFor(
    const QString& databasePath,
    const QString& rootPath,
    const QStringList& legacyPaths = {})
{
    LibraryRootSpec root;
    root.rootId = QStringLiteral("test-root");
    root.path = rootPath;
    root.kind = LibraryRootKind::Reference;

    LibraryOpenOptions options;
    options.databasePath = databasePath;
    options.roots = {root};
    options.legacyDatabasePaths = legacyPaths;
    return options;
}

int scalarCount(const QString& databasePath, const QString& table)
{
    const QString connectionName = QStringLiteral("LibraryCoreTest_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    int result = -1;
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
                result = query.value(0).toInt();
            }
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return result;
}

QByteArray fileHash(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return {};
    }
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

bool createLegacyDatabase(
    const QString& path,
    const QString& mediaPath)
{
    const QString connectionName = QStringLiteral("LegacyLibraryTest_%1")
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    bool result = false;
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(
            QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(path);
        if (database.open())
        {
            QSqlQuery query(database);
            result = query.exec(QStringLiteral(
                "CREATE TABLE MusicInfo("
                "musicId TEXT, musicName TEXT, musicSinger TEXT, albumName TEXT, "
                "musicUrl TEXT, duration INTEGER, isLike INTEGER, isHistory INTEGER)"));
            if (result)
            {
                query.prepare(QStringLiteral(
                    "INSERT INTO MusicInfo VALUES(?, ?, ?, ?, ?, ?, ?, ?)"));
                query.addBindValue(QStringLiteral("legacy-song"));
                query.addBindValue(QStringLiteral("Legacy Song"));
                query.addBindValue(QStringLiteral("Legacy Artist"));
                query.addBindValue(QStringLiteral("Legacy Album"));
                query.addBindValue(QUrl::fromLocalFile(mediaPath).toString(QUrl::FullyEncoded));
                query.addBindValue(123000);
                query.addBindValue(1);
                query.addBindValue(1);
                result = query.exec();
            }
        }
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
    return result;
}
}

class LibraryCoreTest final : public QObject
{
    Q_OBJECT

private slots:
    void createsSchemaAndDeduplicatesAssets();
    void preservesIdentityAcrossRename();
    void preservesEntryWhenContentChanges();
    void keepsFavoriteWhenRootIsOffline();
    void ignoresUntilObservedContentChanges();
    void cancelledScanKeepsLastProjection();
    void migratesLegacyDatabaseOnceWithoutModifyingSource();
    void reconcilesLegacyAssetWithoutFingerprintConflict();
    void keepsSampleFingerprintCollisionsSeparate();
    void readsMetadataAndSortsLocalTracksNaturally();
    void storesPlaylistAgainstStableLibraryIdentity();
    void projectsRemotePlaybackContextIntoPlaylistItems();
    void linksRemoteAndLocalTracksOnlyByFullHash();
};

void LibraryCoreTest::createsSchemaAndDeduplicatesAssets()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("one.mp3")), "same-audio"));
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("two.mp3")), "same-audio"));

    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    QVERIFY2(library.open(optionsFor(databasePath, root)).isReady(), "LibraryCore open failed");
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());

    const QList<LibraryTrack> tracks = library.tracks(LibraryView::Local);
    QCOMPARE(tracks.size(), 2);
    QCOMPARE(tracks.at(0).assetId, tracks.at(1).assetId);
    QVERIFY(tracks.at(0).entryId != tracks.at(1).entryId);
    QCOMPARE(scalarCount(databasePath, QStringLiteral("media_assets")), 1);
    QCOMPARE(scalarCount(databasePath, QStringLiteral("library_entries")), 2);
    QCOMPARE(scalarCount(databasePath, QStringLiteral("library_schema")), 1);
}

void LibraryCoreTest::reconcilesLegacyAssetWithoutFingerprintConflict()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    const QString mediaPath = QDir(root).filePath(QStringLiteral("legacy.mp3"));
    QVERIFY(writeFile(mediaPath, "legacy-import-audio"));
    const QString legacyPath = QDir(temporary.path()).filePath(QStringLiteral("legacy.db"));
    QVERIFY(createLegacyDatabase(legacyPath, mediaPath));

    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    QVERIFY2(library.open(optionsFor(databasePath, root, {legacyPath})).isReady(),
             "LibraryCore open failed");

    const LibraryReconcileResult result = library.reconcileRoot(QStringLiteral("test-root"));
    QVERIFY2(result.succeeded(), qPrintable(result.errors.join(QLatin1Char('\n'))));
    QCOMPARE(scalarCount(databasePath, QStringLiteral("media_assets")), 1);
    QCOMPARE(library.tracks(LibraryView::Local).size(), 1);
}

void LibraryCoreTest::keepsSampleFingerprintCollisionsSeparate()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    QByteArray first(512 * 1024, 'a');
    QByteArray second = first;
    second[128 * 1024] = 'b';
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("first.mp3")), first));
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("second.mp3")), second));

    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore library;
    QVERIFY(library.open(optionsFor(databasePath, root)).isReady());
    const LibraryReconcileResult result = library.reconcileRoot(QStringLiteral("test-root"));

    QVERIFY2(result.succeeded(), qPrintable(result.errors.join(QLatin1Char('\n'))));
    const QList<LibraryTrack> tracks = library.tracks(LibraryView::Local);
    QCOMPARE(tracks.size(), 2);
    QVERIFY(tracks.at(0).assetId != tracks.at(1).assetId);
    QCOMPARE(scalarCount(databasePath, QStringLiteral("media_assets")), 2);
}

void LibraryCoreTest::readsMetadataAndSortsLocalTracksNaturally()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("1. Intro.flac")), "audio-1"));
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("10. Mountain.flac")), "audio-10"));
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("2. Ugly.flac")), "audio-2"));

    const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryOpenOptions options = optionsFor(databasePath, root);
    options.metadataReader = [](const QUrl& url) {
        LibraryMediaMetadata metadata;
        const QString name = QFileInfo(url.toLocalFile()).completeBaseName();
        if (name.startsWith(QStringLiteral("1.")))
            metadata.title = QStringLiteral("Intro");
        else if (name.startsWith(QStringLiteral("2.")))
            metadata.title = QStringLiteral("Ugly");
        else
            metadata.title = QStringLiteral("Mountain");
        metadata.artist = QStringLiteral("No Party For Cao Dong");
        metadata.album = QStringLiteral("The Servile");
        metadata.durationMs = 180000;
        return metadata;
    };

    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    const QList<LibraryTrack> tracks = library.tracks(LibraryView::Local);

    QCOMPARE(tracks.size(), 3);
    QCOMPARE(tracks.at(0).title, QStringLiteral("Intro"));
    QCOMPARE(tracks.at(1).title, QStringLiteral("Ugly"));
    QCOMPARE(tracks.at(2).title, QStringLiteral("Mountain"));
    for (const LibraryTrack& track : tracks)
    {
        QCOMPARE(track.artist, QStringLiteral("No Party For Cao Dong"));
        QCOMPARE(track.album, QStringLiteral("The Servile"));
        QCOMPARE(track.durationMs, qint64(180000));
    }
}

void LibraryCoreTest::preservesIdentityAcrossRename()
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    const QString before = QDir(root).filePath(QStringLiteral("before.mp3"));
    const QString after = QDir(root).filePath(QStringLiteral("after.mp3"));
    QVERIFY(writeFile(before, "rename-audio"));

    LibraryCore library;
    QVERIFY(library.open(optionsFor(
        QDir(temporary.path()).filePath(QStringLiteral("library.db")), root)).isReady());
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    const LibraryTrack original = library.tracks(LibraryView::Local).constFirst();

    QVERIFY(QFile::rename(before, after));
    const LibraryReconcileResult result = library.reconcileRoot(QStringLiteral("test-root"));
    QVERIFY(result.succeeded());
    QCOMPARE(result.moved, 1);
    const LibraryTrack moved = library.tracks(LibraryView::Local).constFirst();
    QCOMPARE(moved.assetId, original.assetId);
    QCOMPARE(moved.entryId, original.entryId);
}

void LibraryCoreTest::preservesEntryWhenContentChanges()
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    const QString path = QDir(root).filePath(QStringLiteral("changed.mp3"));
    QVERIFY(writeFile(path, "version-one"));

    LibraryCore library;
    QVERIFY(library.open(optionsFor(
        QDir(temporary.path()).filePath(QStringLiteral("library.db")), root)).isReady());
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    const LibraryTrack original = library.tracks(LibraryView::Local).constFirst();

    QVERIFY(writeFile(path, "version-two-with-different-content"));
    const LibraryReconcileResult result = library.reconcileRoot(QStringLiteral("test-root"));
    QVERIFY(result.succeeded());
    QCOMPARE(result.changed, 1);
    const LibraryTrack changed = library.tracks(LibraryView::Local).constFirst();
    QCOMPARE(changed.entryId, original.entryId);
    QVERIFY(changed.assetId != original.assetId);
}

void LibraryCoreTest::keepsFavoriteWhenRootIsOffline()
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("favorite.mp3")), "favorite-audio"));

    LibraryCore library;
    QVERIFY(library.open(optionsFor(
        QDir(temporary.path()).filePath(QStringLiteral("library.db")), root)).isReady());
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    const LibraryTrack track = library.tracks(LibraryView::Local).constFirst();
    QVERIFY(library.setFavorite(track.assetId, true));

    QDir temporaryRoot(temporary.path());
    QVERIFY(temporaryRoot.rename(
        QStringLiteral("music"),
        QStringLiteral("music-offline")));
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    QCOMPARE(library.tracks(LibraryView::Local).size(), 0);
    const QList<LibraryTrack> favorites = library.tracks(LibraryView::Favorites);
    QCOMPARE(favorites.size(), 1);
    QCOMPARE(favorites.constFirst().assetId, track.assetId);
    QVERIFY(!favorites.constFirst().available);
}

void LibraryCoreTest::ignoresUntilObservedContentChanges()
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    const QString path = QDir(root).filePath(QStringLiteral("ignored.mp3"));
    QVERIFY(writeFile(path, "ignored-version-one"));

    LibraryCore library;
    QVERIFY(library.open(optionsFor(
        QDir(temporary.path()).filePath(QStringLiteral("library.db")), root)).isReady());
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    const QString entryId = library.tracks(LibraryView::Local).constFirst().entryId;
    QVERIFY(library.ignoreEntry(entryId));
    QCOMPARE(library.tracks(LibraryView::Local).size(), 0);

    QCOMPARE(library.reconcileRoot(QStringLiteral("test-root")).ignored, 1);
    QCOMPARE(library.tracks(LibraryView::Local).size(), 0);
    QVERIFY(writeFile(path, "ignored-version-two"));
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    QCOMPARE(library.tracks(LibraryView::Local).size(), 1);
}

void LibraryCoreTest::cancelledScanKeepsLastProjection()
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    QVERIFY(writeFile(QDir(root).filePath(QStringLiteral("kept.mp3")), "kept-audio"));

    LibraryCore library;
    QVERIFY(library.open(optionsFor(
        QDir(temporary.path()).filePath(QStringLiteral("library.db")), root)).isReady());
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    const LibraryTrack original = library.tracks(LibraryView::Local).constFirst();

    const LibraryReconcileResult cancelled = library.reconcileRoot(
        QStringLiteral("test-root"),
        []() { return true; });
    QVERIFY(cancelled.cancelled);
    const QList<LibraryTrack> tracks = library.tracks(LibraryView::Local);
    QCOMPARE(tracks.size(), 1);
    QCOMPARE(tracks.constFirst().entryId, original.entryId);
}

void LibraryCoreTest::linksRemoteAndLocalTracksOnlyByFullHash()
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    const QString path = QDir(root).filePath(QStringLiteral("Artist - Song.mp3"));
    QVERIFY(writeFile(path, "exact-audio-bytes"));

    LibraryCore library;
    QVERIFY(library.open(optionsFor(
        QDir(temporary.path()).filePath(QStringLiteral("library.db")), root)).isReady());
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    const LibraryTrack local = library.tracks(LibraryView::Local).constFirst();
    QVERIFY(!local.contentHash.isEmpty());

    RemoteCatalogEntry metadataOnly;
    metadataOnly.mediaId = QStringLiteral("remote-metadata-only");
    metadataOnly.versionTag = QStringLiteral("v1");
    metadataOnly.title = local.title;
    metadataOnly.artist = local.artist;
    metadataOnly.album = local.album;
    metadataOnly.streamUrl = QUrl(QStringLiteral("https://example.test/metadata"));

    RemoteCatalogEntry exactMatch = metadataOnly;
    exactMatch.mediaId = QStringLiteral("remote-exact-match");
    exactMatch.streamUrl = QUrl(QStringLiteral("https://example.test/exact"));
    exactMatch.contentHash = local.contentHash;

    RemoteCatalogSnapshot snapshot;
    snapshot.serverId = QStringLiteral("server-1");
    snapshot.protocolVersion = 1;
    snapshot.revision = 1;
    snapshot.entries = {metadataOnly, exactMatch};
    QVERIFY(library.applyRemoteSnapshot(snapshot));

    const QList<LibraryTrack> remote = library.tracks(LibraryView::Remote);
    QCOMPARE(remote.size(), 2);
    QString metadataAssetId;
    QString exactAssetId;
    for (const LibraryTrack& track : remote)
    {
        if (track.sourceUrl == metadataOnly.streamUrl)
        {
            metadataAssetId = track.assetId;
        }
        else if (track.sourceUrl == exactMatch.streamUrl)
        {
            exactAssetId = track.assetId;
        }
    }
    QVERIFY(!metadataAssetId.isEmpty());
    QCOMPARE(exactAssetId, local.assetId);
    QVERIFY(metadataAssetId != local.assetId);
}

void LibraryCoreTest::migratesLegacyDatabaseOnceWithoutModifyingSource()
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    const QString mediaPath = QDir(root).filePath(QStringLiteral("legacy.mp3"));
    QVERIFY(writeFile(mediaPath, "legacy-audio"));
    const QString legacyPath = QDir(temporary.path()).filePath(QStringLiteral("QtMusic.db"));
    QVERIFY(createLegacyDatabase(legacyPath, mediaPath));
    const QByteArray sourceHash = fileHash(legacyPath);

    const QString libraryPath = QDir(temporary.path()).filePath(QStringLiteral("library.db"));
    LibraryCore first;
    QVERIFY(first.open(optionsFor(libraryPath, root, {legacyPath})).isReady());
    QCOMPARE(first.tracks(LibraryView::Local).size(), 1);
    QCOMPARE(first.tracks(LibraryView::Favorites).size(), 1);
    QCOMPARE(first.tracks(LibraryView::Recent).size(), 1);
    QCOMPARE(fileHash(legacyPath), sourceHash);

    LibraryCore second;
    QVERIFY(second.open(optionsFor(libraryPath, root, {legacyPath})).isReady());
    QCOMPARE(second.tracks(LibraryView::Recent).size(), 1);
    QCOMPARE(scalarCount(libraryPath, QStringLiteral("migration_journal")), 1);
    QCOMPARE(fileHash(legacyPath), sourceHash);
}

void LibraryCoreTest::storesPlaylistAgainstStableLibraryIdentity()
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));
    const QString mediaPath = QDir(root).filePath(QStringLiteral("playlist.mp3"));
    QVERIFY(writeFile(mediaPath, "playlist-audio"));

    LibraryCore library;
    QVERIFY(library.open(optionsFor(
        QDir(temporary.path()).filePath(QStringLiteral("library.db")), root)).isReady());
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    const LibraryTrack track = library.tracks(LibraryView::Local).constFirst();

    QString playlistId;
    QString error;
    QVERIFY2(library.createPlaylist(QStringLiteral("测试歌单"), {}, {}, &playlistId, &error),
             qPrintable(error));
    LibraryPlaylistItem item;
    item.assetId = track.assetId;
    item.entryId = track.entryId;
    item.title = track.title;
    item.artist = track.artist;
    item.album = track.album;
    item.sourceUrl = track.sourceUrl.toString(QUrl::FullyEncoded);
    QVERIFY2(library.addPlaylistItem(playlistId, item, &error), qPrintable(error));
    QCOMPARE(library.playlists().size(), 1);
    const QList<LibraryPlaylistItem> items = library.playlistItems(playlistId);
    QCOMPARE(items.size(), 1);
    QCOMPARE(items.constFirst().assetId, track.assetId);
}

void LibraryCoreTest::projectsRemotePlaybackContextIntoPlaylistItems()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("music"));
    QVERIFY(QDir().mkpath(root));

    LibraryCore library;
    QVERIFY(library.open(optionsFor(
        QDir(temporary.path()).filePath(QStringLiteral("library.db")), root)).isReady());

    RemoteCatalogEntry remote;
    remote.mediaId = QStringLiteral("remote-track");
    remote.versionTag = QStringLiteral("v1");
    remote.title = QStringLiteral("Remote Song");
    remote.artist = QStringLiteral("Remote Artist");
    remote.album = QStringLiteral("Remote Album");
    remote.streamUrl = QUrl(QStringLiteral("https://example.test/media/remote-track"));
    remote.downloadUrl = QUrl(QStringLiteral("https://example.test/download/remote-track"));
    remote.coverUrl = QStringLiteral("https://example.test/cover.jpg");
    remote.lyricUrl = QStringLiteral("https://example.test/song.lrc");
    remote.quality = QStringLiteral("flac");
    remote.durationMs = 123000;

    RemoteCatalogSnapshot snapshot;
    snapshot.serverId = QStringLiteral("server-a");
    snapshot.protocolVersion = 1;
    snapshot.revision = 1;
    snapshot.entries = {remote};
    QVERIFY(library.applyRemoteSnapshot(snapshot));

    const LibraryTrack track = library.tracks(LibraryView::Remote).constFirst();
    QString playlistId;
    QString error;
    QVERIFY2(library.createPlaylist(QStringLiteral("Remote"), {}, {}, &playlistId, &error),
             qPrintable(error));
    LibraryPlaylistItem item;
    item.assetId = track.assetId;
    item.entryId = track.entryId;
    item.title = track.title;
    item.artist = track.artist;
    item.album = track.album;
    item.sourceUrl = track.sourceUrl.toString(QUrl::FullyEncoded);
    QVERIFY2(library.addPlaylistItem(playlistId, item, &error), qPrintable(error));

    const LibraryPlaylistItem projected = library.playlistItems(playlistId).constFirst();
    QCOMPARE(projected.requestContextId, QStringLiteral("server-a"));
    QCOMPARE(projected.quality, QStringLiteral("flac"));
    QCOMPARE(projected.durationMs, qint64(123000));
    QCOMPARE(projected.downloadUrl, remote.downloadUrl.toString(QUrl::FullyEncoded));
}

QTEST_MAIN(LibraryCoreTest)
#include "tst_librarycore.moc"
