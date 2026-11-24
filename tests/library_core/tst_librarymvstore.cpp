#include "library_core/librarycore.h"
#include "library_core/librarymvstore.h"
#include "library_core/mvlibrarybridge.h"
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

namespace {
bool write(const QString& path) { QFile file(path); return file.open(QIODevice::WriteOnly) && file.write("video") == 5; }
bool sql(const QString& path, const QString& statement, const QVariantList& args = {}) {
    const QString name = QUuid::createUuid().toString();
    bool ok = false;
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
      if (db.open()) { QSqlQuery query(db); query.prepare(statement); for (const auto& arg : args) query.addBindValue(arg); ok = query.exec(); }
      db.close(); }
    QSqlDatabase::removeDatabase(name); return ok;
}
bool asset(const QString& db, const QString& id, const QString& title, const QString& artist = "Artist") {
    return sql(db, "INSERT INTO media_assets(asset_id,content_fingerprint,title,artist,version_tag,created_at,updated_at) VALUES(?,?,?,?,?,?,?)",
               {id,id,title,artist,"v1","now","now"});
}
}
class LibraryMvStoreTest : public QObject {
    Q_OBJECT
private slots:
    void matchesNamesAndRetainsWebAndManualBindings() {
        QTemporaryDir directory; const QString db = directory.filePath("library.db"), videos = directory.filePath("MV_Video");
        QVERIFY(QDir().mkpath(videos));
        LibraryCore core; LibraryOpenOptions options; options.databasePath = db;
        QVERIFY(core.open(options).isReady());
        QVERIFY(asset(db,"a",QStringLiteral("夜 曲")));
        QVERIFY(asset(db,"b","Another", "Singer"));
        const QString local = QDir(videos).filePath(QStringLiteral("夜曲 [MV].MP4"));
        QVERIFY(write(local)); QVERIFY(write(QDir(videos).filePath("Singer - Another.mkv")));
        QVERIFY(write(QDir(videos).filePath("unknown.avi")));
        QVERIFY(write(QDir(videos).filePath("ignore.txt")));
        LibraryMvStore store(db); QString error;
        QVERIFY2(store.scanDirectory(videos,&error),qPrintable(error));
        auto records = store.videos(&error); QCOMPARE(records.size(),3);
        MvVideo a;
        for (const auto& video : records) if (video.audioAssetId == "a") a = video;
        QVERIFY(!a.mvId.isEmpty()); QCOMPARE(a.preferredUrl(),QUrl::fromLocalFile(local));
        a.webUrl = QUrl("https://media.test/video.mp4?signature=keep%2Fthis");
        QVERIFY2(store.saveBinding(a,&error),qPrintable(error));
        QVERIFY(store.scanDirectory(videos,&error)); QCOMPARE(store.videos().size(),3);
        QVERIFY(QFile::remove(local));
        QVERIFY(store.scanDirectory(videos,&error));
        for (const auto& video : store.videos()) if (video.audioAssetId == "a") {
            QVERIFY(video.manualBinding); QVERIFY(!video.localAvailable); QCOMPARE(video.preferredUrl(),a.webUrl);
        }
        a.audioAssetId = "b"; QVERIFY(!store.saveBinding(a,&error)); // cannot steal an existing audio binding
        LibraryMvStore readOnly(db,true);
        QVERIFY(!readOnly.scanDirectory(videos,&error)); QVERIFY(!readOnly.saveBinding(a,&error)); QCOMPARE(readOnly.videos().size(),3);
    }
    void ambiguousTitlesWaitForAudioAndPreferFilename() {
        QTemporaryDir directory; const QString db = directory.filePath("library.db"), videos = directory.filePath("MV_Video");
        QVERIFY(QDir().mkpath(videos));
        LibraryCore core; LibraryOpenOptions options; options.databasePath = db; QVERIFY(core.open(options).isReady());
        QVERIFY(asset(db,"a","Same","ArtistA")); QVERIFY(asset(db,"b","Same","ArtistB"));
        QVERIFY(write(QDir(videos).filePath("Same.mp4"))); QVERIFY(write(QDir(videos).filePath("Later.mp4")));
        LibraryMvStore store(db); QString error; QVERIFY(store.scanDirectory(videos,&error));
        for (const auto& video : store.videos()) QVERIFY(video.audioAssetId.isEmpty());
        QVERIFY(asset(db,"c","Later"));
        QVERIFY(sql(db,"INSERT INTO library_entries(entry_id,asset_id,source_url,source_kind,state,observed_fingerprint,created_at,updated_at) VALUES(?,?,?,'local','available','f','now','now')",
                    {"entry","a",QUrl::fromLocalFile(directory.filePath("Same.flac")).toString()}));
        QVERIFY(store.scanDirectory(videos,&error));
        for (const auto& video : store.videos()) QCOMPARE(video.audioAssetId,video.title == "Same" ? QString("a") : QString("c"));
    }
    void fillsWebOnlyBindingAndMovesAutomaticLocalSource() {
        QTemporaryDir directory; const QString db = directory.filePath("library.db"), videos = directory.filePath("MV_Video");
        QVERIFY(QDir().mkpath(videos));
        LibraryCore core; LibraryOpenOptions options; options.databasePath = db; QVERIFY(core.open(options).isReady());
        QVERIFY(asset(db,"a","Song"));
        LibraryMvStore store(db); QString error; MvVideo video; video.title = "Song"; video.audioAssetId = "a"; video.webUrl = QUrl("https://media.test/song.mp4");
        QVERIFY(store.saveBinding(video,&error));
        const QString path = QDir(videos).filePath("Song.mp4"); QVERIFY(write(path));
        QVERIFY(store.scanDirectory(videos,&error)); QCOMPARE(store.videos().size(),1);
        QCOMPARE(store.videos().first().preferredUrl(),QUrl::fromLocalFile(path));
        QCOMPARE(store.videos().first().webUrl,video.webUrl); QVERIFY(store.videos().first().manualBinding);
        video = store.videos().first(); video.webUrl = QUrl("file:///bad"); QVERIFY(!store.saveBinding(video,&error));
        video.webUrl = {}; video.localUrl = {}; QVERIFY(!store.saveBinding(video,&error));
    }
    void upgradeFromSchemaFiveAndWatcherDiscoversChanges() {
        QTemporaryDir directory; const QString db = directory.filePath("library.db");
        LibraryCore core; LibraryOpenOptions options; options.databasePath = db; QVERIFY(core.open(options).isReady());
        QVERIFY(sql(db,"DROP TABLE mv_videos")); QVERIFY(sql(db,"UPDATE library_schema SET version=5"));
        QVERIFY(core.open(options).isReady()); QVERIFY(asset(db,"a","watched"));
        MvLibraryBridge bridge(&core,directory.path()); QSignalSpy changes(&bridge,&MvLibraryBridge::changed);
        QTRY_VERIFY_WITH_TIMEOUT(changes.count()>0,5000);
        QVERIFY(write(QDir(bridge.videoDirectory()).filePath("watched.mp4")));
        QTRY_COMPARE_WITH_TIMEOUT(bridge.videos().size(),1,6000);
        QCOMPARE(bridge.videos().first().audioAssetId,QString("a"));
    }
    void movedFilesKeepIdentityAndManualUnbindingStaysUnbound() {
        QTemporaryDir directory; const QString db=directory.filePath("library.db"), videos=directory.filePath("MV_Video");
        QVERIFY(QDir().mkpath(QDir(videos).filePath("nested")));
        LibraryCore core; LibraryOpenOptions options; options.databasePath=db; QVERIFY(core.open(options).isReady());
        QVERIFY(asset(db,"a","Song"));
        const QString old=QDir(videos).filePath("Song.mp4"), moved=QDir(videos).filePath("nested/Song.mp4"); QVERIFY(write(old));
        LibraryMvStore store(db); QString error; QVERIFY(store.scanDirectory(videos,&error));
        const QString id=store.videos().first().mvId;
        QVERIFY(QFile::rename(old,moved)); QVERIFY(store.scanDirectory(videos,&error));
        auto records=store.videos(); QCOMPARE(records.size(),1); QCOMPARE(records.first().mvId,id);
        QCOMPARE(records.first().localUrl,QUrl::fromLocalFile(moved));
        auto video=records.first(); video.audioAssetId.clear(); QVERIFY(store.saveBinding(video,&error));
        QVERIFY(store.scanDirectory(videos,&error)); QVERIFY(store.videos().first().audioAssetId.isEmpty());
        video.audioAssetId="nonexistent"; QVERIFY(!store.saveBinding(video,&error));
        QVERIFY(store.videos().first().audioAssetId.isEmpty());
    }
};
QTEST_GUILESS_MAIN(LibraryMvStoreTest)
#include "tst_librarymvstore.moc"
