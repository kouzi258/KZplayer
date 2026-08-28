#include "media_cache/mediacachegateway.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class MediaCacheGatewayTest : public QObject
{
    Q_OBJECT

private slots:
    void rewritesEligibleHttpMedia();
    void bypassesUnstableHttpMedia();
};

namespace
{
PlayableMedia eligibleMedia()
{
    PlayableMedia media;
    media.mediaId = QStringLiteral("music-1");
    media.sourceKind = MediaSourceKind::Http;
    media.playbackUrl =
        QUrl(QStringLiteral("https://example.invalid/media"));
    media.fileSize = 1024;
    media.contentType = QStringLiteral("audio/mpeg");
    media.acceptsRanges = true;
    media.etag = QStringLiteral("\"stable\"");
    media.versionTag =
        QStringLiteral("etag:\"stable\"");
    media.qualityProfile = QStringLiteral("standard");
    return media;
}
}

void MediaCacheGatewayTest::rewritesEligibleHttpMedia()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    MediaCacheConfig config = MediaCacheConfig::defaults();
    config.rootPath = temporary.path();

    MediaCacheGateway gateway;
    QSignalSpy readySpy(
        &gateway,
        &MediaCacheGateway::leaseReady);
    gateway.start(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot().available,
        3000);

    gateway.requestPlaybackLease(
        7,
        eligibleMedia());
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.size(), 1, 3000);
    const PlayableMedia rewritten =
        qvariant_cast<PlayableMedia>(
            readySpy.at(0).at(1));
    QCOMPARE(rewritten.playbackUrl.scheme(),
             QStringLiteral("http"));
    QCOMPARE(rewritten.playbackUrl.host(),
             QStringLiteral("127.0.0.1"));
    QVERIFY(rewritten.playbackUrl.port() > 0);
    gateway.shutdown();
}

void MediaCacheGatewayTest::bypassesUnstableHttpMedia()
{
    MediaCacheGateway gateway;
    QSignalSpy bypassSpy(
        &gateway,
        &MediaCacheGateway::leaseBypassed);
    PlayableMedia media = eligibleMedia();
    media.etag = QStringLiteral("W/\"weak\"");
    media.lastModified.clear();
    media.versionTag =
        QStringLiteral("etag:W/\"weak\"");

    gateway.requestPlaybackLease(8, media);
    QCOMPARE(bypassSpy.size(), 1);
    const PlayableMedia bypassed =
        qvariant_cast<PlayableMedia>(
            bypassSpy.at(0).at(1));
    QCOMPARE(bypassed.playbackUrl, media.playbackUrl);
}

QTEST_APPLESS_MAIN(MediaCacheGatewayTest)

#include "tst_mediacachegateway.moc"
