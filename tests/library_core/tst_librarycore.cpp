#include "library_core/librarycore.h"
#include "library_core/libraryusersyncstore.h"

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

bool runStatements(const QString& path, const QStringList& statements)
{
    const QString connection = QUuid::createUuid().toString();
    bool ok = false;
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        ok = db.open();
        for (const auto& sql : statements)
            ok = ok && QSqlQuery(db).exec(sql);
    }
    QSqlDatabase::removeDatabase(connection);
    return ok;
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
    void portableRootsExcludeParentMusic();
    void reusesOnlyUnchangedMetadata();
    void retriesIncompleteMetadataAndRejectsUnstableScans();
    void copyIsNotAMoveWhenOriginalStillExists();
    void preservesIdentityAcrossRename();
    void preservesEntryWhenContentChanges();
    void keepsFavoriteWhenRootIsOffline();
    void ignoresUntilObservedContentChanges();
    void cancelledScanKeepsLastProjection();
    void migratesLegacyDatabaseOnceWithoutModifyingSource();
    void importsLegacyAfterLocalScan();
    void retriesMissingLegacyFilesAndOldPlaylistFormat();
    void rollsBackBothImportsOnBrokenPlaylist();
    void readOnlyRejectsUnsupportedVersionWithoutChangingIt();
    void reconcilesLegacyAssetWithoutFingerprintConflict();
    void keepsSampleFingerprintCollisionsSeparate();
    void readsMetadataAndSortsLocalTracksNaturally();
    void storesPlaylistAgainstStableLibraryIdentity();
    void playlistKeepsSelectedCopy_data();
    void playlistKeepsSelectedCopy();
    void playlistRespectsAssetScopeAndLocalUrlFallback();
    void projectsRemotePlaybackContextIntoPlaylistItems();
    void linksRemoteAndLocalTracksOnlyByFullHash();
};

void LibraryCoreTest::portableRootsExcludeParentMusic()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto app = temp.filePath("test");
    QVERIFY(QDir().mkpath(temp.filePath("musics")));
    QVERIFY(QDir().mkpath(temp.filePath("test/MUSIC")));
    const auto portable = LibraryCore::defaultRoots(app, true);
    QCOMPARE(portable.size(), 2);
    QCOMPARE(portable.first().kind, LibraryRootKind::Managed);
    for (const auto& root : portable)
        QCOMPARE(QFileInfo(root.path).absolutePath(), app);
    const auto standard = LibraryCore::defaultRoots(app);
    QCOMPARE(standard.size(), 3);
    QCOMPARE(standard.last().path, temp.filePath("musics"));
}

void LibraryCoreTest::reusesOnlyUnchangedMetadata()
{
    QTemporaryDir temp;
    const auto root = temp.filePath("music");
    QVERIFY(QDir().mkpath(root));
    const auto original = QDir(root).filePath("Z.flac");
    QVERIFY(writeFile(original, "first version"));
    const auto stamp = QFileInfo(original).lastModified();
    auto options = optionsFor(temp.filePath("library.db"), root);
    int probes = 0;
    options.metadataReader = [&](const QUrl&) {
        LibraryMediaMetadata tags;
        tags.title = QStringLiteral("Track %1").arg(++probes);
        tags.durationMs = 120000;
        return tags;
    };
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    const auto scan = [&] { return library.reconcileRoot(QStringLiteral("test-root")); };
    QVERIFY(scan().succeeded());
    QCOMPARE(probes, 1);
    const auto previous = library.tracks(LibraryView::Local).constFirst();
    const auto unchanged = scan();
    QVERIFY(unchanged.succeeded());
    QCOMPARE(unchanged.discovered, 1);
    QCOMPARE(unchanged.changed, 0);
    QCOMPARE(probes, 1);
    QCOMPARE(library.tracks(LibraryView::Local).constFirst().title, previous.title);

    // A replacement can preserve both file length and modification time.
    QVERIFY(writeFile(original, "other version"));
    QFile replacement(original);
    QVERIFY(replacement.open(QIODevice::ReadWrite));
    QVERIFY(replacement.setFileTime(stamp, QFileDevice::FileModificationTime));
    replacement.close();
    QCOMPARE(scan().changed, 1);
    QCOMPARE(probes, 2);
    const auto current = library.tracks(LibraryView::Local).constFirst();
    QCOMPARE(current.entryId, previous.entryId);
    QVERIFY(current.assetId != previous.assetId);
    QCOMPARE(current.title, QStringLiteral("Track 2"));
}

void LibraryCoreTest::retriesIncompleteMetadataAndRejectsUnstableScans()
{
    QTemporaryDir temp;
    const auto root = temp.filePath("Music");
    QVERIFY(QDir().mkpath(root));
    const auto file = QDir(root).filePath("demo.ogg");
    QVERIFY(writeFile(file, "first"));
    auto options = optionsFor(temp.filePath("library.db"), root);
    int probes = 0;
    bool replaced = false;
    options.metadataReader = [&](const QUrl&) {
        LibraryMediaMetadata metadata;
        if (++probes > 1)
            metadata.durationMs = 180000;
        if (probes == 3)
            replaced = writeFile(file, "replaced while reading");
        return metadata;
    };
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    const auto scan = [&] { return library.reconcileRoot(QStringLiteral("test-root")); };
    QVERIFY(scan().succeeded());
    QVERIFY(scan().succeeded());
    QCOMPARE(probes, 2);
    const auto original = library.tracks(LibraryView::Local).constFirst();
    QCOMPARE(original.durationMs, 180000);
    QVERIFY(writeFile(file, "second"));
    QVERIFY(!scan().succeeded());
    QVERIFY(replaced);
    QCOMPARE(library.tracks(LibraryView::Local).constFirst().assetId, original.assetId);
    QCOMPARE(scan().changed, 1);
    QVERIFY(library.tracks(LibraryView::Local).constFirst().assetId != original.assetId);
}

void LibraryCoreTest::copyIsNotAMoveWhenOriginalStillExists()
{
    QTemporaryDir temp;
    const auto root = temp.filePath("music");
    QVERIFY(QDir().mkpath(root));
    const auto original = QDir(root).filePath("Z-original.mp3");
    const auto copy = QDir(root).filePath("A-copy.mp3");
    QVERIFY(writeFile(original, "same-audio"));
    LibraryCore library;
    QVERIFY(library.open(optionsFor(temp.filePath("library.db"), root)).isReady());
    const auto scan = [&] { return library.reconcileRoot(QStringLiteral("test-root")); };
    QVERIFY(scan().succeeded());
    const auto id = library.tracks(LibraryView::Local).constFirst().entryId;
    QVERIFY(QFile::copy(original, copy));
    const auto added = scan();
    QVERIFY(added.succeeded());
    QCOMPARE(added.moved, 0);
    QCOMPARE(added.inserted, 1);
    const auto tracks = library.tracks(LibraryView::Local);
    QCOMPARE(tracks.size(), 2);
    for (const auto& song : tracks)
        QCOMPARE(song.entryId == id, QFileInfo(song.sourceUrl.toLocalFile()).fileName() == "Z-original.mp3");
    QVERIFY(QFile::remove(copy));
    QCOMPARE(scan().offline, 1);
    QCOMPARE(scan().offline, 0); // Still offline, no new transition.
    QCOMPARE(library.tracks(LibraryView::Local).constFirst().entryId, id);
}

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
    QVERIFY(writeFile(QDir(root).filePath("from-phone.OpUs"), "voice"));
    QVERIFY(writeFile(QDir(root).filePath("pending.opus.part"), "incomplete"));
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root")).succeeded());
    QCOMPARE(library.tracks(LibraryView::Local).size(), 3);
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
    QVERIFY(library.reconcileRoot(QStringLiteral("test-root"), [] { return true; }).cancelled);
    QCOMPARE(library.tracks(LibraryView::Local).size(), 1);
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

void LibraryCoreTest::importsLegacyAfterLocalScan()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const auto media = tmp.filePath("first.mp3");
    QVERIFY(writeFile(media, "scanned before import"));
    auto options = optionsFor(tmp.filePath("library.db"), tmp.path());
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    QVERIFY(library.reconcileRoot("test-root").succeeded());
    const auto before = library.tracks(LibraryView::Local);
    QCOMPARE(before.size(), 1);
    const auto file = tmp.filePath("QtMusic.db");
    QVERIFY(createLegacyDatabase(file, media));
    options.legacyDatabasePaths = {file, file};
    const auto opened = library.open(options);
    QVERIFY2(opened.isReady(), qPrintable(opened.message));
    QVERIFY(library.open(options).isReady());
    const auto liked = library.tracks(LibraryView::Favorites);
    const auto recent = library.tracks(LibraryView::Recent);
    QCOMPARE(liked.size(), 1);
    QCOMPARE(recent.size(), 1);
    QCOMPARE(liked.first().assetId, before.first().assetId);
    QCOMPARE(recent.first().entryId, before.first().entryId);
    QCOMPARE(scalarCount(options.databasePath, "media_assets"), 1);
    QCOMPARE(scalarCount(options.databasePath, "playback_history"), 1);
}

void LibraryCoreTest::retriesMissingLegacyFilesAndOldPlaylistFormat()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const auto media = tmp.filePath("later.mp3");
    const auto old = tmp.filePath("QtMusic.db");
    const auto lists = tmp.filePath("playlist_module.db");
    auto options = optionsFor(tmp.filePath("library.db"), tmp.path(), {old});
    options.legacyPlaylistDatabasePaths = {lists};
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    QCOMPARE(scalarCount(options.databasePath, "migration_journal"), 0);
    QVERIFY(writeFile(media, "later"));
    QVERIFY(createLegacyDatabase(old, media));
    // The original playlist schema predates the optional cover_path column.
    QVERIFY(runStatements(lists, {
        "CREATE TABLE playlists(id,name,description,created_at,updated_at)",
        "INSERT INTO playlists VALUES(1,'Old mix','Notes','2020','2021')",
        "CREATE TABLE playlist_songs(id,playlist_id,music_id,title,artist,album,source_url,position,added_at)",
        "INSERT INTO playlist_songs VALUES(1,1,'legacy-song','Original','A','B','',1,'2021')"}));
    const auto oldHash = fileHash(old);
    const auto listHash = fileHash(lists);
    const auto opened = library.open(options);
    QVERIFY2(opened.isReady(), qPrintable(opened.message));
    QCOMPARE(library.playlists().size(), 1);
    const auto list = library.playlists().first();
    QVERIFY(list.coverPath.isEmpty());
    QCOMPARE(list.name, QStringLiteral("Old mix"));
    const auto items = library.playlistItems(list.playlistId);
    QCOMPARE(items.size(), 1);
    const auto songs = library.tracks(LibraryView::Favorites);
    QCOMPARE(songs.size(), 1);
    QCOMPARE(items.first().assetId, songs.first().assetId);
    QCOMPARE(items.first().entryId, songs.first().entryId);
    QVERIFY(library.open(options).isReady());
    QCOMPARE(library.playlists().size(), 1);
    QCOMPARE(library.playlistItems(list.playlistId).size(), 1);
    QCOMPARE(scalarCount(options.databasePath, "migration_journal"), 2);
    QCOMPARE(scalarCount(options.databasePath, "playback_history"), 1);
    QCOMPARE(fileHash(old), oldHash);
    QCOMPARE(fileHash(lists), listHash);
}

void LibraryCoreTest::rollsBackBothImportsOnBrokenPlaylist()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    auto options = optionsFor(tmp.filePath("library.db"), tmp.path());
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    const auto old = tmp.filePath("QtMusic.db");
    const auto lists = tmp.filePath("playlist_module.db");
    const auto song = tmp.filePath("old.mp3");
    QVERIFY(writeFile(song, "music"));
    QVERIFY(createLegacyDatabase(old, song));
    QVERIFY(runStatements(lists, {
        "CREATE TABLE playlists(id,name,description,cover_path,created_at,updated_at)",
        "INSERT INTO playlists VALUES(5,'Broken','Notes','image','2021','2021')",
        "CREATE TABLE playlist_songs(id)"}));
    options.legacyDatabasePaths = {old};
    options.legacyPlaylistDatabasePaths = {lists};
    const auto open = library.open(options);
    QVERIFY(!open.isReady());
    QVERIFY(!open.message.isEmpty());
    for (const auto* table : {"media_assets", "favorites", "playback_history", "playlists", "migration_journal"})
        QCOMPARE(scalarCount(options.databasePath, table), 0);
    QVERIFY(runStatements(lists, {"DROP TABLE playlist_songs",
        "CREATE TABLE playlist_songs(id,playlist_id,music_id,title,artist,album,source_url,position,added_at)"}));
    QVERIFY(library.open(options).isReady());
    QCOMPARE(scalarCount(options.databasePath, "migration_journal"), 2);
    QCOMPARE(scalarCount(options.databasePath, "favorites"), 1);
    QCOMPARE(library.playlists().size(), 1);
    QCOMPARE(library.playlists().first().coverPath, QStringLiteral("image"));
}

void LibraryCoreTest::readOnlyRejectsUnsupportedVersionWithoutChangingIt()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    auto options = optionsFor(tmp.filePath("library.db"), tmp.path());
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    options.readOnly = true;
    QVERIFY(library.open(options).isReady());
    for (int version : {999, 0, 1})
    {
        QVERIFY(runStatements(options.databasePath,
                             {QStringLiteral("UPDATE library_schema SET version=%1").arg(version)}));
        const auto before = fileHash(options.databasePath);
        const auto open = library.open(options);
        QVERIFY(!open.isReady());
        QVERIFY(!open.message.isEmpty());
        QVERIFY(!library.isReady());
        QCOMPARE(fileHash(options.databasePath), before);
    }
    options.readOnly = false;
    QVERIFY(library.open(options).isReady());
    options.readOnly = true;
    QVERIFY(library.open(options).isReady());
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

void LibraryCoreTest::playlistKeepsSelectedCopy_data()
{
    QTest::addColumn<bool>("sync");
    QTest::addColumn<bool>("withEntryId");
    QTest::newRow("local-id") << false << true;
    QTest::newRow("local-url") << false << false;
    QTest::newRow("sync-id") << true << true;
    QTest::newRow("sync-url") << true << false;
}

void LibraryCoreTest::playlistKeepsSelectedCopy()
{
    QFETCH(bool, sync);
    QFETCH(bool, withEntryId);
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(writeFile(tmp.filePath("first.mp3"), "same track"));
    QVERIFY(QFile::copy(tmp.filePath("first.mp3"), tmp.filePath("second copy.mp3")));
    LibraryCore library;
    QVERIFY(library.open(optionsFor(tmp.filePath("library.db"), tmp.path())).isReady());
    QVERIFY(library.reconcileRoot("test-root").succeeded());
    const auto tracks = library.tracks(LibraryView::Local);
    QCOMPARE(tracks.size(), 2);
    QCOMPARE(tracks.first().assetId, tracks.last().assetId);
    QVERIFY(tracks.first().entryId != tracks.last().entryId);
    LibraryUserSyncStore store(library.databasePath());
    QString error;
    QVERIFY2(store.initialize(&error), qPrintable(error));
    for (const auto& track : tracks)
    {
        QString playlist;
        QVERIFY(library.createPlaylist(track.entryId, {}, {}, &playlist, &error));
        LibraryPlaylistItem item;
        item.title = track.title;
        item.assetId = track.assetId;
        if (withEntryId)
            item.entryId = track.entryId;
        else
            item.sourceUrl = track.sourceUrl.toString(QUrl::FullyEncoded);
        const auto add = [&] {
            return sync ? store.addPlaylistItem(playlist, item, "account", 0, &error)
                        : library.addPlaylistItem(playlist, item, &error);
        };
        QVERIFY2(add(), qPrintable(error));
        QVERIFY2(add(), qPrintable(error));
        const auto saved = library.playlistItems(playlist);
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved.first().entryId, track.entryId);
        QCOMPARE(QUrl(saved.first().sourceUrl), track.sourceUrl);
    }
}

void LibraryCoreTest::playlistRespectsAssetScopeAndLocalUrlFallback()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QVERIFY(writeFile(tmp.filePath("a.mp3"), "one"));
    QVERIFY(writeFile(tmp.filePath("b.mp3"), "two"));
    LibraryCore library;
    QVERIFY(library.open(optionsFor(tmp.filePath("library.db"), tmp.path())).isReady());
    QVERIFY(library.reconcileRoot("test-root").succeeded());
    const auto tracks = library.tracks(LibraryView::Local);
    QCOMPARE(tracks.size(), 2);
    QVERIFY(tracks.first().assetId != tracks.last().assetId);
    LibraryUserSyncStore store(library.databasePath());
    QString error, playlist;
    QVERIFY(store.initialize(&error));
    QVERIFY(library.createPlaylist("Source checks", {}, {}, &playlist, &error));
    LibraryPlaylistItem item;
    item.title = "Test";
    item.entryId = tracks.first().entryId;
    item.sourceUrl = tracks.first().sourceUrl.toLocalFile();
    item.assetId = "missing";
    QVERIFY(!store.addPlaylistItem(playlist, item, "account", 0, &error));
    QVERIFY(library.playlistItems(playlist).isEmpty());
    QVERIFY(library.addPlaylistItem(playlist, item, &error));
    item.assetId = tracks.last().assetId;
    QVERIFY(library.addPlaylistItem(playlist, item, &error));
    const auto saved = library.playlistItems(playlist);
    QCOMPARE(saved.size(), 2);
    QCOMPARE(saved.first().entryId, tracks.first().entryId);
    QCOMPARE(saved.last().entryId, tracks.last().entryId);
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
