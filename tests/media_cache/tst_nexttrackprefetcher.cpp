#include "media_cache/mediacachegateway.h"
#include "media_cache/nexttrackprefetcher.h"

#include <QTest>
#include <memory>

class FakePrefetchResolver final
    : public IMediaSourceResolver
{
    Q_OBJECT

public:
    using IMediaSourceResolver::IMediaSourceResolver;

    void resolve(quint64 sessionId,
                 const PlaybackQueueItem& item) override
    {
        ++resolveCount;
        lastSessionId = sessionId;
        lastItem = item;
    }

    void cancelBefore(quint64 sessionId) override
    {
        lastCancellation = sessionId;
    }

    int resolveCount = 0;
    quint64 lastSessionId = 0;
    quint64 lastCancellation = 0;
    PlaybackQueueItem lastItem;
};

class NextTrackPrefetcherTest : public QObject
{
    Q_OBJECT

private slots:
    void acceptsOnlyHttpCandidates();
    void stopsWhenGatewayIsDestroyedFirst();
};

void NextTrackPrefetcherTest::acceptsOnlyHttpCandidates()
{
    MediaCacheGateway gateway;
    FakePrefetchResolver resolver;
    NextTrackPrefetcher prefetcher(
        &resolver,
        &gateway);

    PlaybackQueueItem local;
    local.musicId = QStringLiteral("local");
    local.url = QUrl::fromLocalFile(
        QStringLiteral("C:/music/local.mp3"));
    prefetcher.schedule(1, local);
    QCOMPARE(resolver.resolveCount, 0);

    PlaybackQueueItem remote;
    remote.musicId = QStringLiteral("remote");
    remote.url =
        QUrl(QStringLiteral("https://example.invalid/media"));
    prefetcher.schedule(2, remote);
    QCOMPARE(resolver.resolveCount, 1);
    QCOMPARE(resolver.lastItem.musicId,
             QStringLiteral("remote"));

    prefetcher.cancel();
    QVERIFY(resolver.lastCancellation
            > resolver.lastSessionId);
}

void NextTrackPrefetcherTest::stopsWhenGatewayIsDestroyedFirst()
{
    auto gateway = std::make_unique<MediaCacheGateway>();
    FakePrefetchResolver resolver;
    NextTrackPrefetcher prefetcher(&resolver, gateway.get());
    PlaybackQueueItem remote;
    remote.url = QUrl(QStringLiteral("https://example.invalid/media"));
    prefetcher.schedule(1, remote);
    QCOMPARE(resolver.resolveCount, 1);
    gateway.reset();
    prefetcher.schedule(2, remote);
    QCOMPARE(resolver.resolveCount, 1);
    QVERIFY(resolver.lastCancellation > resolver.lastSessionId);
}

QTEST_APPLESS_MAIN(NextTrackPrefetcherTest)

#include "tst_nexttrackprefetcher.moc"
