#include "media_cache/mediacachekey.h"
#include "media_cache/mediacacheworker.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class MediaCacheWorkerContractTest : public QObject
{
    Q_OBJECT

private slots:
    void initializesAndRegistersEligibleMedia();
};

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

QTEST_GUILESS_MAIN(MediaCacheWorkerContractTest)

#include "tst_mediacacheworker_contract.moc"
