#include "lan_connection/lancatalogclient.h"
#include "lan_connection/lanconnectionservice.h"
#include "lan_connection/lancredentialstore.h"
#include "media_cache/mediacachegateway.h"
#include "mediasourceresolver.h"
#include "tests/lan_connection/lan_server_process.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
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
constexpr int kTimeoutMs = 15000;
constexpr qint64 kChunkSize = 64 * 1024;

bool writeFixture(
    const QString& path,
    int seed,
    qint64 size)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    {
        return false;
    }
    QByteArray bytes;
    bytes.resize(static_cast<qsizetype>(size));
    for (qint64 index = 0; index < size; ++index)
    {
        bytes[static_cast<qsizetype>(index)] =
            static_cast<char>((index * 31 + seed) & 0xff);
    }
    QFile file(path);
    return file.open(QIODevice::WriteOnly)
        && file.write(bytes) == bytes.size();
}

QByteArray fixtureBytes(int seed, qint64 size)
{
    QByteArray bytes;
    bytes.resize(static_cast<qsizetype>(size));
    for (qint64 index = 0; index < size; ++index)
    {
        bytes[static_cast<qsizetype>(index)] =
            static_cast<char>((index * 31 + seed) & 0xff);
    }
    return bytes;
}

bool waitForState(
    ILanConnectionService& service,
    const QString& serverId,
    LanConnectionState expected)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < kTimeoutMs)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (service.state(serverId) == expected)
        {
            return true;
        }
        QTest::qWait(20);
    }
    return false;
}

QString candidateWithState(
    ILanConnectionService& service,
    LanConnectionState expected)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < kTimeoutMs)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        for (const LanServerCandidate& candidate : service.candidates())
        {
            if (service.state(candidate.serverId) == expected)
            {
                return candidate.serverId;
            }
        }
        QTest::qWait(20);
    }
    return {};
}

bool takeSnapshot(
    QSignalSpy& spy,
    RemoteCatalogSnapshot* snapshot)
{
    if (spy.isEmpty() && !spy.wait(kTimeoutMs))
    {
        return false;
    }
    if (spy.isEmpty())
    {
        return false;
    }
    *snapshot = qvariant_cast<RemoteCatalogSnapshot>(
        spy.constLast().constFirst());
    return true;
}

bool takeRevision(
    QSignalSpy& spy,
    RemoteCatalogRevision* revision)
{
    if (spy.isEmpty() && !spy.wait(kTimeoutMs))
    {
        return false;
    }
    if (spy.isEmpty())
    {
        return false;
    }
    *revision = qvariant_cast<RemoteCatalogRevision>(
        spy.constLast().constFirst());
    return true;
}

const RemoteCatalogEntry* entryNamed(
    const RemoteCatalogSnapshot& snapshot,
    const QString& title)
{
    for (const RemoteCatalogEntry& entry : snapshot.entries)
    {
        if (entry.title == title)
        {
            return &entry;
        }
    }
    return nullptr;
}

bool resolveMedia(
    DefaultMediaSourceResolver& resolver,
    const RemoteCatalogEntry& entry,
    const QString& serverId,
    quint64 sessionId,
    PlayableMedia* media,
    QString* error = nullptr)
{
    QSignalSpy resolved(&resolver,
                        &DefaultMediaSourceResolver::mediaResolved);
    QSignalSpy failed(&resolver,
                      &DefaultMediaSourceResolver::resolveFailed);
    PlaybackQueueItem item;
    item.musicId = entry.mediaId;
    item.title = entry.title;
    item.artist = entry.artist;
    item.album = entry.album;
    item.url = entry.streamUrl;
    item.downloadUrl = entry.downloadUrl.toString();
    item.quality = entry.quality;
    item.requestContextId = serverId;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&resolver,
                     &DefaultMediaSourceResolver::mediaResolved,
                     &loop, &QEventLoop::quit);
    QObject::connect(&resolver,
                     &DefaultMediaSourceResolver::resolveFailed,
                     &loop, &QEventLoop::quit);
    QObject::connect(&timeout, &QTimer::timeout,
                     &loop, &QEventLoop::quit);
    timeout.start(kTimeoutMs);
    resolver.resolve(sessionId, item);
    if (resolved.isEmpty() && failed.isEmpty())
    {
        loop.exec();
    }
    if (resolved.isEmpty() && failed.isEmpty())
    {
        if (error)
        {
            *error = QStringLiteral("media resolution timed out");
        }
        return false;
    }
    if (!failed.isEmpty() || resolved.isEmpty())
    {
        if (error && !failed.isEmpty())
        {
            const MediaResolveError failure =
                qvariant_cast<MediaResolveError>(
                    failed.constLast().at(1));
            *error = QStringLiteral("resolve error %1: %2")
                .arg(static_cast<int>(failure.code))
                .arg(failure.message);
        }
        return false;
    }
    *media = qvariant_cast<PlayableMedia>(
        resolved.constLast().at(1));
    return media->isValid();
}

bool takeLease(
    QSignalSpy& ready,
    quint64 sessionId,
    PlayableMedia* media)
{
    if (ready.isEmpty() && !ready.wait(kTimeoutMs))
    {
        return false;
    }
    for (const QList<QVariant>& values : ready)
    {
        if (values.at(0).toULongLong() == sessionId)
        {
            *media = qvariant_cast<PlayableMedia>(values.at(1));
            return true;
        }
    }
    return false;
}

QByteArray getUrl(const QUrl& url, int* status)
{
    QNetworkAccessManager manager;
    QNetworkReply* reply = manager.get(QNetworkRequest(url));
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::finished,
                     &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout,
                     &loop, &QEventLoop::quit);
    timer.start(kTimeoutMs);
    loop.exec();
    if (!reply->isFinished())
    {
        reply->abort();
    }
    *status = reply->attribute(
        QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray bytes = reply->readAll();
    reply->deleteLater();
    return bytes;
}

MediaCacheConfig cacheConfig(const QString& root)
{
    MediaCacheConfig config = MediaCacheConfig::defaults();
    config.enabled = true;
    config.rootPath = root;
    config.diskLimitBytes = 64LL * 1024 * 1024;
    config.memoryLimitBytes = 8LL * 1024 * 1024;
    config.chunkSizeBytes = kChunkSize;
    config.maxMergedFetchBytes = 4 * kChunkSize;
    return config.normalized();
}

qint64 deviceLastSeen(
    const QJsonArray& devices,
    const QString& deviceId)
{
    for (const QJsonValue& value : devices)
    {
        const QJsonObject device = value.toObject();
        if (device.value(QStringLiteral("deviceId")).toString()
            == deviceId)
        {
            return device.value(QStringLiteral("lastSeenAtMs"))
                .toVariant()
                .toLongLong();
        }
    }
    return -1;
}
}

class LanConnectionIntegrationTest final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void verifiesTrustedLanVerticalSlice();

private:
    QString m_nodeExecutable;
    QString m_serverRoot;
};

void LanConnectionIntegrationTest::initTestCase()
{
    m_nodeExecutable = qEnvironmentVariable("QTMUSIC_TEST_NODE");
    m_serverRoot = qEnvironmentVariable("QTMUSIC_TEST_LAN_SERVER_ROOT");
    if (m_nodeExecutable.isEmpty() || m_serverRoot.isEmpty())
    {
        QSKIP("Node-backed LAN server integration is not configured");
    }
}

void LanConnectionIntegrationTest::verifiesTrustedLanVerticalSlice()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString dataRoot = QDir(temporary.path())
        .filePath(QStringLiteral("server-data"));
    const QString musicRoot = QDir(dataRoot)
        .filePath(QStringLiteral("music"));
    constexpr int cachedSeed = 17;
    constexpr int uncachedSeed = 29;
    constexpr qint64 payloadSize = 3 * kChunkSize + 317;
    QVERIFY(writeFixture(QDir(musicRoot).filePath(
                             QStringLiteral("Cached Track.mp3")),
                         cachedSeed,
                         payloadSize));
    QVERIFY(writeFixture(QDir(musicRoot).filePath(
                             QStringLiteral("Uncached Track.mp3")),
                         uncachedSeed,
                         payloadSize));

    LanServerProcess server(m_nodeExecutable, m_serverRoot);
    QString error;
    QVERIFY2(server.start(dataRoot, &error), qPrintable(error));
    int unsignedStatus = 0;
    const auto anonymous = getUrl(server.adminUrl(), &unsignedStatus);
    QCOMPARE(unsignedStatus, 403);
    QVERIFY(!anonymous.contains("const csrf="));

    auto store = std::make_unique<EphemeralLanCredentialStore>();
    EphemeralLanCredentialStore* storeView = store.get();
    LanConnectionService connections(std::move(store), 1);
    connections.addManualAddress(server.serverUrl().toString());
    const QList<LanServerCandidate> initial = connections.candidates();
    QCOMPARE(initial.size(), 1);
    connections.connectToServer(initial.constFirst().serverId);
    const QString serverId = candidateWithState(
        connections, LanConnectionState::PairingRequired);
    QVERIFY2(!serverId.isEmpty(),
             qPrintable(connections.statusMessage(
                 initial.constFirst().serverId)));
    QCOMPARE(connections.observedFingerprint(serverId).size(), 32);

    QString pairingCode;
    QVERIFY2(server.issuePairingCode(&pairingCode, &error),
             qPrintable(error));
    connections.pair(serverId, pairingCode, true);
    connections.pair(serverId, pairingCode, true);
    QCOMPARE(connections.pendingOperationCount(), 1);
    QVERIFY2(waitForState(connections, serverId,
                          LanConnectionState::Online),
             qPrintable(connections.statusMessage(serverId)));
    const LanRequestContext context =
        connections.requestContext(serverId);
    QVERIFY(context.isValid());
    connections.addManualAddress(server.serverUrl().toString());
    QCOMPARE(connections.candidates().size(), 1);
    QCOMPARE(connections.state(serverId), LanConnectionState::Online);

    LanCatalogClient catalog(&connections);
    QSignalSpy snapshotSpy(&catalog,
                           &LanCatalogClient::snapshotReady);
    QSignalSpy catalogFailed(&catalog,
                             &LanCatalogClient::failed);
    catalog.fetchSnapshot(serverId);
    RemoteCatalogSnapshot snapshot;
    QVERIFY2(takeSnapshot(snapshotSpy, &snapshot),
             catalogFailed.isEmpty()
                 ? "catalog snapshot timed out"
                 : qPrintable(catalogFailed.constLast().at(1).toString()));
    QCOMPARE(snapshot.serverId, serverId);
    QCOMPARE(snapshot.entries.size(), 2);
    const qint64 initialRevision = snapshot.revision;
    const RemoteCatalogEntry* cachedEntry =
        entryNamed(snapshot, QStringLiteral("Cached Track"));
    const RemoteCatalogEntry* uncachedEntry =
        entryNamed(snapshot, QStringLiteral("Uncached Track"));
    QVERIFY(cachedEntry);
    QVERIFY(uncachedEntry);

    DefaultMediaSourceResolver resolver;
    resolver.setLanConnectionService(&connections);
    PlayableMedia cachedMedia;
    PlayableMedia uncachedMedia;
    QVERIFY2(resolveMedia(resolver, *cachedEntry, serverId, 10,
                          &cachedMedia, &error),
             qPrintable(error));
    QVERIFY2(resolveMedia(resolver, *uncachedEntry, serverId, 11,
                          &uncachedMedia, &error),
             qPrintable(error));
    QCOMPARE(cachedMedia.fileSize, payloadSize);
    QVERIFY(cachedMedia.acceptsRanges);
    QCOMPARE(cachedMedia.requestContext.serverId, serverId);

    const QString cacheRoot = QDir(temporary.path())
        .filePath(QStringLiteral("media-cache"));
    MediaCacheGateway cache;
    QSignalSpy leaseReady(&cache, &MediaCacheGateway::leaseReady);
    QSignalSpy offlineUnavailable(
        &cache, &MediaCacheGateway::offlineLeaseUnavailable);
    cache.start(cacheConfig(cacheRoot));
    QTRY_VERIFY_WITH_TIMEOUT(cache.healthSnapshot().available, 5000);
    cache.requestPlaybackLease(100, cachedMedia);
    PlayableMedia cachedLease;
    QVERIFY(takeLease(leaseReady, 100, &cachedLease));
    int status = 0;
    QCOMPARE(getUrl(cachedLease.playbackUrl, &status),
             fixtureBytes(cachedSeed, payloadSize));
    QCOMPARE(status, 200);
    cache.releaseSession(100);

    server.stop();
    connections.connectToServer(serverId);
    QVERIFY(waitForState(connections, serverId,
                         LanConnectionState::ServerUnavailable));
    QVERIFY(!connections.requestContext(serverId).isValid());

    leaseReady.clear();
    cache.requestOfflineLease(101, cachedMedia);
    PlayableMedia offlineLease;
    QVERIFY(takeLease(leaseReady, 101, &offlineLease));
    QCOMPARE(getUrl(offlineLease.playbackUrl, &status),
             fixtureBytes(cachedSeed, payloadSize));
    QCOMPARE(status, 200);

    offlineUnavailable.clear();
    cache.requestOfflineLease(102, uncachedMedia);
    QTRY_COMPARE_WITH_TIMEOUT(offlineUnavailable.size(), 1, 5000);

    QVERIFY(writeFixture(QDir(musicRoot).filePath(
                             QStringLiteral("New Track.mp3")),
                         41,
                         kChunkSize));
    QVERIFY2(server.restart(&error), qPrintable(error));
    connections.connectToServer(serverId);
    QVERIFY2(waitForState(connections, serverId,
                          LanConnectionState::Online),
             qPrintable(connections.statusMessage(serverId)));

    QSignalSpy revisionSpy(&catalog,
                           &LanCatalogClient::revisionReady);
    catalogFailed.clear();
    catalog.fetchChanges(serverId, initialRevision);
    RemoteCatalogRevision revision;
    QVERIFY2(takeRevision(revisionSpy, &revision),
             catalogFailed.isEmpty()
                 ? "catalog revision timed out"
                 : qPrintable(catalogFailed.constLast().at(1).toString()));
    QCOMPARE(revision.baseRevision, initialRevision);
    QVERIFY(revision.targetRevision > initialRevision);
    QVERIFY(!revision.changes.isEmpty());

    const std::optional<LanServerCredential> credential =
        storeView->load(serverId);
    QVERIFY(credential.has_value());
    QJsonArray devicesBefore;
    QVERIFY2(server.devices(&devicesBefore, &error), qPrintable(error));
    const qint64 lastSeenBefore = deviceLastSeen(
        devicesBefore, credential->deviceId);
    QVERIFY(lastSeenBefore > 0);

    server.stop();
    QVERIFY2(server.replaceCertificate(&error), qPrintable(error));
    QVERIFY2(server.restart(&error), qPrintable(error));
    connections.connectToServer(serverId);
    QVERIFY2(waitForState(connections, serverId,
                          LanConnectionState::CertificateMismatch),
             qPrintable(connections.statusMessage(serverId)));
    QVERIFY(!connections.requestContext(serverId).isValid());

    QJsonArray devicesAfter;
    QVERIFY2(server.devices(&devicesAfter, &error), qPrintable(error));
    QCOMPARE(deviceLastSeen(devicesAfter, credential->deviceId),
             lastSeenBefore);
    QVERIFY(!server.capturedOutputContains(credential->bearerToken));
    QVERIFY(!server.capturedOutputContains(
        QByteArrayLiteral("BEGIN PRIVATE KEY")));
    QFile deviceDatabase(QDir(dataRoot).filePath(
        QStringLiteral("devices.db")));
    QVERIFY(deviceDatabase.open(QIODevice::ReadOnly));
    const QByteArray databaseBytes = deviceDatabase.readAll();
    QVERIFY(!databaseBytes.contains(credential->bearerToken));
    QVERIFY(!databaseBytes.contains(
        QByteArrayLiteral("BEGIN PRIVATE KEY")));

    cache.shutdown();
}

QTEST_GUILESS_MAIN(LanConnectionIntegrationTest)
#include "tst_lanconnectionintegration.moc"
