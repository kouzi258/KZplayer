#include "media_cache/mediacachegateway.h"
#include "media_cache/mediacachekey.h"
#include "media_cache/remoterangefetcher.h"
#include "tests/media_cache/fakerangeoriginprocess.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

namespace
{
constexpr qint64 kChunkSize = 64 * 1024;
constexpr qint64 kPayloadSize = 4 * kChunkSize;
constexpr int kPayloadSeed = 23;
constexpr int kTimeoutMs = 10000;

struct HttpResult
{
    int status = 0;
    QNetworkReply::NetworkError networkError =
        QNetworkReply::NoError;
    QByteArray bytes;
};

MediaCacheConfig cacheConfig(const QString& rootPath)
{
    MediaCacheConfig config = MediaCacheConfig::defaults();
    config.enabled = true;
    config.rootPath = rootPath;
    config.diskLimitBytes = 64LL * 1024 * 1024;
    config.memoryLimitBytes = 8LL * 1024 * 1024;
    config.chunkSizeBytes = kChunkSize;
    config.maxMergedFetchBytes = 4 * kChunkSize;
    return config.normalized();
}

PlayableMedia mediaFor(
    const FakeRangeOriginProcess& origin)
{
    PlayableMedia media;
    media.mediaId = QStringLiteral("integration-media");
    media.sourceKind = MediaSourceKind::Http;
    media.playbackUrl = origin.originUrl();
    media.title = QStringLiteral("Integration Fixture");
    media.fileSize = origin.payloadSize();
    media.contentType = QStringLiteral("audio/mpeg");
    media.acceptsRanges = true;
    media.etag = QStringLiteral("\"fixture-v1\"");
    media.lastModified =
        QStringLiteral("Wed, 29 Jul 2026 00:00:00 GMT");
    media.qualityProfile = QStringLiteral("standard");
    media.versionTag =
        QStringLiteral("etag:\"fixture-v1\"");
    return media;
}

HttpResult getUrl(
    const QUrl& url,
    const QByteArray& range = {})
{
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    if (!range.isEmpty())
    {
        request.setRawHeader(
            QByteArrayLiteral("Range"),
            range);
    }
    QNetworkReply* reply = manager.get(request);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(
        reply,
        &QNetworkReply::finished,
        &loop,
        &QEventLoop::quit);
    QObject::connect(
        &timeout,
        &QTimer::timeout,
        &loop,
        &QEventLoop::quit);
    timeout.start(kTimeoutMs);
    loop.exec();
    if (!reply->isFinished())
    {
        reply->abort();
    }

    HttpResult result;
    result.status = reply->attribute(
        QNetworkRequest::HttpStatusCodeAttribute).toInt();
    result.networkError = reply->error();
    result.bytes = reply->readAll();
    reply->deleteLater();
    return result;
}

bool takeLease(
    QSignalSpy& readySpy,
    quint64 sessionId,
    PlayableMedia* rewritten)
{
    if (readySpy.isEmpty()
        && !readySpy.wait(kTimeoutMs))
    {
        return false;
    }
    for (const QList<QVariant>& arguments :
         readySpy)
    {
        if (arguments.size() < 2
            || arguments.at(0).toULongLong()
                   != sessionId)
        {
            continue;
        }
        if (rewritten)
        {
            *rewritten =
                qvariant_cast<PlayableMedia>(
                    arguments.at(1));
        }
        return true;
    }
    return false;
}

qint64 counter(
    FakeRangeOriginProcess& origin,
    const QString& name)
{
    QJsonObject state;
    if (!origin.state(&state))
    {
        return -1;
    }
    return state.value(name).toVariant().toLongLong();
}

RemoteRangeRequest remoteRequest(
    const FakeRangeOriginProcess& origin,
    quint64 requestId)
{
    return RemoteRangeRequest{
        requestId,
        origin.originUrl(),
        ByteSpan{0, kChunkSize - 1},
        origin.payloadSize(),
        QStringLiteral("\"fixture-v1\""),
        QStringLiteral(
            "Wed, 29 Jul 2026 00:00:00 GMT")};
}

QList<QByteArray> authorizationHeaders(
    FakeRangeOriginProcess& origin)
{
    QJsonObject state;
    if (!origin.state(&state))
    {
        return {};
    }
    QList<QByteArray> headers;
    const QJsonArray values = state.value(
        QStringLiteral("authorization_headers")).toArray();
    for (const QJsonValue& value : values)
    {
        headers.append(value.toString().toLatin1());
    }
    return headers;
}
}

class MediaCacheIntegrationTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void fetchesThenUsesMemory();
    void authorizesProtectedRanges();
    void usesDiskAfterRestart();
    void deduplicatesOverlappingRequests();
    void playsCompleteCacheAfterOriginStops();
    void recoversCorruptChunk();
    void rejectsInvalidOriginResponses();

private:
    QString m_pythonExecutable;
    QString m_scriptPath;
};

void MediaCacheIntegrationTest::initTestCase()
{
    m_pythonExecutable =
        qEnvironmentVariable(
            "QTMUSIC_TEST_PYTHON");
    m_scriptPath =
        qEnvironmentVariable(
            "QTMUSIC_TEST_RANGE_ORIGIN");
    if (m_pythonExecutable.isEmpty()
        || m_scriptPath.isEmpty())
    {
        QSKIP(
            "Python-backed Range origin is not configured");
    }
}

void MediaCacheIntegrationTest::
    fetchesThenUsesMemory()
{
    FakeRangeOriginProcess server(
        m_pythonExecutable,
        m_scriptPath);
    QString error;
    QVERIFY2(
        server.start(
            kPayloadSize,
            kPayloadSeed,
            &error),
        qPrintable(error));
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    MediaCacheGateway gateway;
    QSignalSpy readySpy(
        &gateway,
        &MediaCacheGateway::leaseReady);
    gateway.start(cacheConfig(temporary.path()));
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot().available,
        5000);

    gateway.requestPlaybackLease(
        1,
        mediaFor(server));
    PlayableMedia rewritten;
    QVERIFY(takeLease(readySpy, 1, &rewritten));

    const QByteArray range =
        QByteArrayLiteral("bytes=0-65535");
    const HttpResult first =
        getUrl(rewritten.playbackUrl, range);
    QCOMPARE(first.status, 206);
    QCOMPARE(
        first.bytes,
        server.expectedBytes(0, kChunkSize));
    const qint64 afterFirst =
        counter(server, QStringLiteral("range_requests"));
    QCOMPARE(afterFirst, 1);

    const HttpResult second =
        getUrl(rewritten.playbackUrl, range);
    QCOMPARE(second.status, 206);
    QCOMPARE(second.bytes, first.bytes);
    QCOMPARE(
        counter(server, QStringLiteral("range_requests")),
        afterFirst);
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot()
                .diagnostics.memoryHits
            >= 1,
        3000);
    gateway.shutdown();
}

void MediaCacheIntegrationTest::authorizesProtectedRanges()
{
    FakeRangeOriginProcess server(
        m_pythonExecutable,
        m_scriptPath);
    QString error;
    QVERIFY2(server.start(kPayloadSize, kPayloadSeed, &error),
             qPrintable(error));
    QVERIFY2(server.setProfile(
                 QJsonObject{{QStringLiteral("required_token"),
                              QStringLiteral("test-token")}},
                 &error),
             qPrintable(error));
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    MediaCacheGateway gateway;
    QSignalSpy readySpy(
        &gateway,
        &MediaCacheGateway::leaseReady);
    gateway.start(cacheConfig(temporary.path()));
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot().available,
        5000);

    PlayableMedia media = mediaFor(server);
    media.requestContext = LanRequestContext{
        QStringLiteral("server-a"),
        QByteArrayLiteral("test-token"),
        QByteArray(32, '\x24')};
    gateway.requestPlaybackLease(90, media);
    PlayableMedia rewritten;
    const bool leaseReady = takeLease(readySpy, 90, &rewritten);
    const MediaCacheHealthSnapshot health = gateway.healthSnapshot();
    QVERIFY2(
        leaseReady,
        qPrintable(QStringLiteral("%1 (pending=%2)")
                       .arg(health.lastError)
                       .arg(health.pendingLeaseCount)));
    const HttpResult result = getUrl(
        rewritten.playbackUrl,
        QByteArrayLiteral("bytes=0-65535"));
    QCOMPARE(result.status, 206);
    QCOMPARE(
        authorizationHeaders(server),
        QList<QByteArray>{
            QByteArrayLiteral("Bearer test-token")});
    gateway.shutdown();
}

void MediaCacheIntegrationTest::usesDiskAfterRestart()
{
    FakeRangeOriginProcess server(
        m_pythonExecutable,
        m_scriptPath);
    QString error;
    QVERIFY2(
        server.start(
            kPayloadSize,
            kPayloadSeed,
            &error),
        qPrintable(error));
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const MediaCacheConfig config =
        cacheConfig(temporary.path());
    const PlayableMedia media = mediaFor(server);

    {
        MediaCacheGateway gateway;
        QSignalSpy readySpy(
            &gateway,
            &MediaCacheGateway::leaseReady);
        gateway.start(config);
        QTRY_VERIFY_WITH_TIMEOUT(
            gateway.healthSnapshot().available,
            5000);
        gateway.requestPlaybackLease(2, media);
        PlayableMedia rewritten;
        QVERIFY(takeLease(readySpy, 2, &rewritten));
        QCOMPARE(
            getUrl(
                rewritten.playbackUrl,
                QByteArrayLiteral("bytes=0-65535"))
                .status,
            206);
        gateway.shutdown();
    }
    const qint64 beforeRestart =
        counter(server, QStringLiteral("range_requests"));
    QCOMPARE(beforeRestart, 1);

    {
        MediaCacheGateway gateway;
        QSignalSpy readySpy(
            &gateway,
            &MediaCacheGateway::leaseReady);
        gateway.start(config);
        QTRY_VERIFY_WITH_TIMEOUT(
            gateway.healthSnapshot().available,
            5000);
        gateway.requestPlaybackLease(3, media);
        PlayableMedia rewritten;
        QVERIFY(takeLease(readySpy, 3, &rewritten));
        const HttpResult result =
            getUrl(
                rewritten.playbackUrl,
                QByteArrayLiteral("bytes=0-65535"));
        QCOMPARE(result.status, 206);
        QCOMPARE(
            result.bytes,
            server.expectedBytes(0, kChunkSize));
        QCOMPARE(
            counter(
                server,
                QStringLiteral("range_requests")),
            beforeRestart);
        QTRY_VERIFY_WITH_TIMEOUT(
            gateway.healthSnapshot()
                    .diagnostics.diskHits
                >= 1,
            3000);
        gateway.shutdown();
    }
}

void MediaCacheIntegrationTest::
    deduplicatesOverlappingRequests()
{
    FakeRangeOriginProcess server(
        m_pythonExecutable,
        m_scriptPath);
    QString error;
    QVERIFY2(
        server.start(
            kPayloadSize,
            kPayloadSeed,
            &error),
        qPrintable(error));
    QVERIFY2(
        server.setProfile(
            QJsonObject{
                {QStringLiteral("delay_ms"), 200}},
            &error),
        qPrintable(error));
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    MediaCacheGateway gateway;
    QSignalSpy readySpy(
        &gateway,
        &MediaCacheGateway::leaseReady);
    gateway.start(cacheConfig(temporary.path()));
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot().available,
        5000);
    gateway.requestPlaybackLease(
        4,
        mediaFor(server));
    PlayableMedia rewritten;
    QVERIFY(takeLease(readySpy, 4, &rewritten));

    QNetworkAccessManager manager;
    QNetworkRequest request(rewritten.playbackUrl);
    request.setRawHeader(
        QByteArrayLiteral("Range"),
        QByteArrayLiteral("bytes=0-65535"));
    QNetworkReply* first = manager.get(request);
    QNetworkReply* second = manager.get(request);
    QSignalSpy firstFinished(
        first,
        &QNetworkReply::finished);
    QSignalSpy secondFinished(
        second,
        &QNetworkReply::finished);
    QTRY_COMPARE_WITH_TIMEOUT(
        firstFinished.size(),
        1,
        kTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(
        secondFinished.size(),
        1,
        kTimeoutMs);
    QCOMPARE(
        first->attribute(
                 QNetworkRequest::HttpStatusCodeAttribute)
            .toInt(),
        206);
    QCOMPARE(
        second->attribute(
                  QNetworkRequest::HttpStatusCodeAttribute)
            .toInt(),
        206);
    QCOMPARE(first->readAll(), second->readAll());
    first->deleteLater();
    second->deleteLater();

    QCOMPARE(
        counter(server, QStringLiteral("range_requests")),
        1);
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot()
                .diagnostics.deduplicatedFetches
            >= 1,
        3000);
    gateway.shutdown();
}

void MediaCacheIntegrationTest::
    playsCompleteCacheAfterOriginStops()
{
    FakeRangeOriginProcess server(
        m_pythonExecutable,
        m_scriptPath);
    QString error;
    QVERIFY2(
        server.start(
            kPayloadSize,
            kPayloadSeed,
            &error),
        qPrintable(error));
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const MediaCacheConfig config =
        cacheConfig(temporary.path());
    const PlayableMedia media = mediaFor(server);
    const QByteArray expected =
        server.expectedBytes(0, kPayloadSize);

    {
        MediaCacheGateway gateway;
        QSignalSpy readySpy(
            &gateway,
            &MediaCacheGateway::leaseReady);
        gateway.start(config);
        QTRY_VERIFY_WITH_TIMEOUT(
            gateway.healthSnapshot().available,
            5000);
        gateway.requestPlaybackLease(5, media);
        PlayableMedia rewritten;
        QVERIFY(takeLease(readySpy, 5, &rewritten));
        const HttpResult result =
            getUrl(rewritten.playbackUrl);
        QCOMPARE(result.status, 200);
        QCOMPARE(result.bytes, expected);
        gateway.shutdown();
    }
    server.stop();

    MediaCacheGateway gateway;
    QSignalSpy readySpy(
        &gateway,
        &MediaCacheGateway::leaseReady);
    QSignalSpy unavailableSpy(
        &gateway,
        &MediaCacheGateway::offlineLeaseUnavailable);
    gateway.start(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot().available,
        5000);
    gateway.requestOfflineLease(6, media);
    PlayableMedia rewritten;
    QVERIFY(takeLease(readySpy, 6, &rewritten));
    QCOMPARE(unavailableSpy.size(), 0);
    const HttpResult result =
        getUrl(rewritten.playbackUrl);
    QCOMPARE(result.status, 200);
    QCOMPARE(result.bytes, expected);
    QCOMPARE(
        gateway.healthSnapshot()
            .diagnostics.fallbackCount,
        quint64(1));
    gateway.shutdown();
}

void MediaCacheIntegrationTest::recoversCorruptChunk()
{
    FakeRangeOriginProcess server(
        m_pythonExecutable,
        m_scriptPath);
    QString error;
    QVERIFY2(
        server.start(
            kPayloadSize,
            kPayloadSeed,
            &error),
        qPrintable(error));
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const MediaCacheConfig config =
        cacheConfig(temporary.path());
    const PlayableMedia media = mediaFor(server);

    {
        MediaCacheGateway gateway;
        QSignalSpy readySpy(
            &gateway,
            &MediaCacheGateway::leaseReady);
        gateway.start(config);
        QTRY_VERIFY_WITH_TIMEOUT(
            gateway.healthSnapshot().available,
            5000);
        gateway.requestPlaybackLease(7, media);
        PlayableMedia rewritten;
        QVERIFY(takeLease(readySpy, 7, &rewritten));
        QCOMPARE(
            getUrl(
                rewritten.playbackUrl,
                QByteArrayLiteral("bytes=0-65535"))
                .status,
            206);
        gateway.shutdown();
    }

    const QString cacheKey =
        MediaCacheKey::fromIdentity(
            MediaCacheIdentity{
                media.mediaId,
                media.versionTag,
                media.qualityProfile});
    const QString chunkPath =
        QDir(temporary.path()).filePath(
            cacheKey
            + QStringLiteral(
                "/chunks/00000000.chunk"));
    QFile chunk(chunkPath);
    QVERIFY(chunk.open(
        QIODevice::ReadWrite));
    QByteArray firstByte = chunk.read(1);
    QCOMPARE(firstByte.size(), 1);
    firstByte[0] =
        static_cast<char>(firstByte[0] ^ 0x7f);
    QVERIFY(chunk.seek(0));
    QCOMPARE(chunk.write(firstByte), qint64(1));
    chunk.close();

    const qint64 beforeRecovery =
        counter(server, QStringLiteral("range_requests"));
    MediaCacheGateway gateway;
    QSignalSpy readySpy(
        &gateway,
        &MediaCacheGateway::leaseReady);
    gateway.start(config);
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot().available,
        5000);
    gateway.requestPlaybackLease(8, media);
    PlayableMedia rewritten;
    QVERIFY(takeLease(readySpy, 8, &rewritten));
    const HttpResult result =
        getUrl(
            rewritten.playbackUrl,
            QByteArrayLiteral("bytes=0-65535"));
    QCOMPARE(result.status, 206);
    QCOMPARE(
        result.bytes,
        server.expectedBytes(0, kChunkSize));
    QCOMPARE(
        counter(server, QStringLiteral("range_requests")),
        beforeRecovery + 1);
    QTRY_VERIFY_WITH_TIMEOUT(
        gateway.healthSnapshot()
                .diagnostics.checksumFailures
            >= 1,
        3000);
    gateway.shutdown();
}

void MediaCacheIntegrationTest::
    rejectsInvalidOriginResponses()
{
    FakeRangeOriginProcess server(
        m_pythonExecutable,
        m_scriptPath);
    QString controlError;
    QVERIFY2(
        server.start(
            kPayloadSize,
            kPayloadSeed,
            &controlError),
        qPrintable(controlError));
    RemoteRangeFetcher fetcher(4 * kChunkSize);
    QSignalSpy failedSpy(
        &fetcher,
        &RemoteRangeFetcher::fetchFailed);

    QVERIFY2(
        server.setProfile(
            QJsonObject{
                {QStringLiteral("ignore_range"), true}},
            &controlError),
        qPrintable(controlError));
    fetcher.fetch(remoteRequest(server, 101));
    QTRY_COMPARE_WITH_TIMEOUT(
        failedSpy.size(),
        1,
        kTimeoutMs);
    const RemoteRangeError ignoredRangeError =
        qvariant_cast<RemoteRangeError>(
            failedSpy.at(0).at(1));
    QVERIFY(
        ignoredRangeError.code
            == RemoteRangeErrorCode::OriginVersionChanged
        || ignoredRangeError.code
               == RemoteRangeErrorCode::InvalidResponse);

    failedSpy.clear();
    QVERIFY(server.reset(&controlError));
    QVERIFY2(
        server.setProfile(
            QJsonObject{
                {QStringLiteral(
                     "reported_total_delta"),
                 1}},
            &controlError),
        qPrintable(controlError));
    fetcher.fetch(remoteRequest(server, 102));
    QTRY_COMPARE_WITH_TIMEOUT(
        failedSpy.size(),
        1,
        kTimeoutMs);
    QCOMPARE(
        qvariant_cast<RemoteRangeError>(
            failedSpy.at(0).at(1)).code,
        RemoteRangeErrorCode::InvalidResponse);

    failedSpy.clear();
    QVERIFY(server.reset(&controlError));
    QVERIFY2(
        server.setProfile(
            QJsonObject{
                {QStringLiteral("etag"),
                 QStringLiteral("\"fixture-v2\"")}},
            &controlError),
        qPrintable(controlError));
    fetcher.fetch(remoteRequest(server, 103));
    QTRY_COMPARE_WITH_TIMEOUT(
        failedSpy.size(),
        1,
        kTimeoutMs);
    QCOMPARE(
        qvariant_cast<RemoteRangeError>(
            failedSpy.at(0).at(1)).code,
        RemoteRangeErrorCode::OriginVersionChanged);

    failedSpy.clear();
    QVERIFY(server.reset(&controlError));
    QVERIFY2(
        server.setProfile(
            QJsonObject{
                {QStringLiteral(
                     "truncate_after_bytes"),
                 1024}},
            &controlError),
        qPrintable(controlError));
    fetcher.fetch(remoteRequest(server, 104));
    QTRY_COMPARE_WITH_TIMEOUT(
        failedSpy.size(),
        1,
        kTimeoutMs);
}

QTEST_GUILESS_MAIN(MediaCacheIntegrationTest)

#include "tst_mediacacheintegration.moc"
