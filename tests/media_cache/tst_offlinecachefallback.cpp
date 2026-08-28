#include "media_cache/diskchunkstore.h"
#include "media_cache/mediacacheworker.h"

#include <QDateTime>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class OfflineCacheFallbackTest : public QObject
{
    Q_OBJECT

private slots:
    void createsLeaseOnlyForCompleteEntry();
};

void OfflineCacheFallbackTest::
    createsLeaseOnlyForCompleteEntry()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const MediaCacheIdentity identity{
        QStringLiteral("offline-music"),
        QStringLiteral("etag:\"offline-v1\""),
        QStringLiteral("standard")};

    DiskChunkStore store(temporary.path());
    QVERIFY(store.initialize());
    CacheManifest manifest;
    QVERIFY(store.createManifest(
        identity,
        700,
        QStringLiteral("audio/mpeg"),
        512,
        &manifest));
    QVERIFY(store.commitChunk(
        manifest.cacheKey(),
        0,
        QByteArray(512, '\x31')));
    QVERIFY(store.commitChunk(
        manifest.cacheKey(),
        1,
        QByteArray(188, '\x32')));

    MediaCacheConfig config = MediaCacheConfig::defaults();
    config.rootPath = temporary.path();
    config.chunkSizeBytes = 512;
    MediaCacheWorker worker;
    QSignalSpy initializedSpy(
        &worker,
        &MediaCacheWorker::initialized);
    QSignalSpy leaseSpy(
        &worker,
        &MediaCacheWorker::offlinePlaybackLeaseReady);
    worker.initialize(config);
    QCOMPARE(initializedSpy.size(), 1);
    QVERIFY(initializedSpy.at(0).at(0).toBool());

    worker.createOfflinePlaybackLease(
        1,
        9,
        identity.mediaId,
        identity.qualityProfile,
        QDateTime::currentMSecsSinceEpoch() + 60000);
    QCOMPARE(leaseSpy.size(), 1);
    const CacheEntrySummary summary =
        qvariant_cast<CacheEntrySummary>(
            leaseSpy.at(0).at(2));
    QVERIFY(summary.complete);
    QCOMPARE(summary.cacheKey, manifest.cacheKey());
    QVERIFY(leaseSpy.at(0).at(3).toUrl().isValid());
}

QTEST_APPLESS_MAIN(OfflineCacheFallbackTest)

#include "tst_offlinecachefallback.moc"
