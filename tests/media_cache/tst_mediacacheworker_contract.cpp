#include "media_cache/mediacachekey.h"
#include "media_cache/mediacacheworker.h"
#include "media_cache/diskchunkstore.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QFile>
#include <QTest>

class MediaCacheWorkerContractTest : public QObject
{
    Q_OBJECT

private slots:
    void initializesAndRegistersEligibleMedia();
    void adaptiveAudioUsesSmallStartupChunks();
    void downloadAssemblyKeepsServingPlaybackRequests();
    void downloadAssemblyKeepsServingPlaybackRequests_data();
};

void MediaCacheWorkerContractTest::adaptiveAudioUsesSmallStartupChunks()
{
    QTemporaryDir directory;
    MediaCacheConfig config = MediaCacheConfig::defaults();
    config.rootPath = directory.path();
    MediaCacheWorker worker;
    worker.initialize(config);
    CacheMediaSource source;
    source.identity = {QStringLiteral("adaptive"), QStringLiteral("etag:\"aac\""), QStringLiteral("speech-saver")};
    source.originUrl = QUrl(QStringLiteral("https://music.test/media/representations/adaptive/speech-saver/content"));
    source.fileSize = 1024 * 1024;
    source.contentType = QStringLiteral("audio/mp4");
    source.strongEtag = QStringLiteral("\"aac\"");
    worker.ensureMedia(1, source);
    DiskChunkStore disk(config.rootPath);
    CacheManifest manifest;
    QString error;
    QVERIFY2(disk.loadManifest(MediaCacheKey::fromIdentity(source.identity), &manifest, &error), qPrintable(error));
    QCOMPARE(manifest.chunkSize(), 32 * 1024);
}

void MediaCacheWorkerContractTest::
    initializesAndRegistersEligibleMedia()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    MediaCacheConfig config = MediaCacheConfig::defaults();
    config.rootPath = temporary.path();
    MediaCacheWorker worker;
    QSignalSpy initializedSpy(
        &worker,
        &MediaCacheWorker::initialized);
    QSignalSpy readySpy(
        &worker,
        &MediaCacheWorker::mediaReady);

    worker.initialize(config);
    QCOMPARE(initializedSpy.size(), 1);
    QVERIFY(initializedSpy.at(0).at(0).toBool());

    CacheMediaSource source;
    source.identity = MediaCacheIdentity{
        QStringLiteral("music-1"),
        QStringLiteral("etag:\"stable\""),
        QStringLiteral("standard")};
    source.originUrl =
        QUrl(QStringLiteral("https://example.invalid/media"));
    source.fileSize = 1024;
    source.contentType = QStringLiteral("audio/mpeg");
    source.strongEtag = QStringLiteral("\"stable\"");

    worker.ensureMedia(42, source);
    QCOMPARE(readySpy.size(), 1);
    QCOMPARE(readySpy.at(0).at(0).toULongLong(),
             quint64(42));
    QCOMPARE(
        readySpy.at(0).at(1).toString(),
        MediaCacheKey::fromIdentity(source.identity));
}

void MediaCacheWorkerContractTest::downloadAssemblyKeepsServingPlaybackRequests_data()
{
    QTest::addColumn<bool>("cancelAssembly");
    QTest::newRow("complete") << false;
    QTest::newRow("cancel-with-existing-file") << true;
}

void MediaCacheWorkerContractTest::downloadAssemblyKeepsServingPlaybackRequests()
{
    QFETCH(bool, cancelAssembly);
    QTemporaryDir directory;
    MediaCacheConfig config = MediaCacheConfig::defaults();
    config.rootPath = directory.path();
    config.chunkSizeBytes = 64 * 1024;
    MediaCacheWorker worker;
    worker.initialize(config);
    CacheMediaSource source;
    source.identity = {QStringLiteral("large-download"), QStringLiteral("etag:\"stable\""), QStringLiteral("original")};
    source.originUrl = QUrl(QStringLiteral("https://example.invalid/large.flac"));
    source.fileSize = 16 * config.chunkSizeBytes;
    source.strongEtag = QStringLiteral("\"stable\"");
    worker.ensureMedia(1, source);
    const QString key = MediaCacheKey::fromIdentity(source.identity);
    DiskChunkStore disk(config.rootPath);
    QByteArray expected;
    for (int i = 0; i < 16; ++i)
    {
        QByteArray chunk(config.chunkSizeBytes, static_cast<char>(i));
        QString error;
        QVERIFY2(disk.commitChunk(key, i, chunk, nullptr, &error), qPrintable(error));
        expected += chunk;
    }
    QStringList order;
    connect(&worker, &MediaCacheWorker::exportProgress, this, [&](quint64, int current, int total) {
        if (current == total) QMetaObject::invokeMethod(&worker, [&]() {
            worker.requestChunks(99, key, {0}, CacheRequestPriority::Playback);
            if (cancelAssembly) worker.cancelRequest(2);
        }, Qt::QueuedConnection);
    });
    connect(&worker, &MediaCacheWorker::chunkReady, this, [&](quint64 id, const ChunkKey&, const QByteArray&, CacheChunkLevel) {
        if (id == 99) order.append(QStringLiteral("playback"));
    });
    connect(&worker, &MediaCacheWorker::exportReady, this, [&](quint64, const QString&) {
        order.append(QStringLiteral("download"));
    });
    QSignalSpy ready(&worker, &MediaCacheWorker::exportReady);
    QSignalSpy failed(&worker, &MediaCacheWorker::requestFailed);
    const QString destination = directory.filePath(QStringLiteral("large.flac"));
    if (cancelAssembly)
    {
        QFile existing(destination);
        QVERIFY(existing.open(QIODevice::WriteOnly));
        existing.write("previous download");
    }
    worker.exportCompleteMedia(2, key, destination);
    if (cancelAssembly)
    {
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QCOMPARE(qvariant_cast<MediaCacheError>(failed.first().at(1)).code, MediaCacheErrorCode::Cancelled);
        QCOMPARE(ready.size(), 0);
        QFile previous(destination);
        QVERIFY(previous.open(QIODevice::ReadOnly));
        QCOMPARE(previous.readAll(), QByteArrayLiteral("previous download"));
        return;
    }
    QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 1, 3000);
    QTRY_COMPARE(order.size(), 2);
    QCOMPARE(order.first(), QStringLiteral("playback"));
    QFile result(destination);
    QVERIFY(result.open(QIODevice::ReadOnly));
    QCOMPARE(result.readAll(), expected);
    result.close();

    // A user can create another file after the queue reserves a destination.
    QFile other(destination);
    QVERIFY(other.open(QIODevice::WriteOnly | QIODevice::Truncate));
    other.write("unrelated");
    other.close();
    worker.exportCompleteMedia(4, key, destination);
    QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
    QCOMPARE(ready.size(), 1);
    QVERIFY(other.open(QIODevice::ReadOnly));
    QCOMPARE(other.readAll(), QByteArrayLiteral("unrelated"));
}

QTEST_GUILESS_MAIN(MediaCacheWorkerContractTest)

#include "tst_mediacacheworker_contract.moc"
