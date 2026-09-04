#include "interface/ILanConnectionService.h"
#include "lan_connection/lancatalogclient.h"

#include <QSignalSpy>
#include <QTest>
#include <QTcpServer>

class FakeLanConnectionService final : public ILanConnectionService
{
public:
    QList<LanServerCandidate> candidates() const override { return values; }
    LanConnectionState state(const QString&) const override { return currentState; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    LanRequestContext requestContext(const QString&) const override { return context; }
    QByteArray observedFingerprint(const QString&) const override { return {}; }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject*, std::function<void()>) override {}

    QList<LanServerCandidate> values;
    LanConnectionState currentState = LanConnectionState::Offline;
    LanRequestContext context;
};

class LanCatalogClientTest final : public QObject
{
    Q_OBJECT

private slots:
    void decodesServerContract();
    void rejectsIncompleteRevisionBoundary();
    void refusesRequestsWithoutOnlineTrustContext();
    void cancelsBothCatalogRequestKindsAndCanRetry();
};

void LanCatalogClientTest::cancelsBothCatalogRequestKindsAndCanRetry()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    FakeLanConnectionService connections;
    LanServerCandidate candidate;
    candidate.serverId = "test";
    candidate.protocolVersion = 1;
    candidate.addresses = {QUrl(QString("https://127.0.0.1:%1").arg(server.serverPort()))};
    connections.values = {candidate};
    connections.context.serverId = "test";
    connections.context.bearerToken = "token";
    connections.context.certificateSha256 = QByteArray(32, 'x');
    LanCatalogClient client(&connections);
    QSignalSpy failed(&client, &LanCatalogClient::failed);
    QSignalSpy snapshots(&client, &LanCatalogClient::snapshotReady);
    QSignalSpy revisions(&client, &LanCatalogClient::revisionReady);
    client.fetchSnapshot("test");
    client.fetchChanges("test", 1);
    QCOMPARE(client.pendingOperationCount(), 2);
    client.cancelPendingOperations();
    QTRY_COMPARE(client.pendingOperationCount(), 0);
    QCOMPARE(failed.count(), 2);
    QCOMPARE(snapshots.count(), 0);
    QCOMPARE(revisions.count(), 0);
    client.fetchSnapshot("test");
    QCOMPARE(client.pendingOperationCount(), 1);
    client.cancelPendingOperations();
    QTRY_COMPARE(client.pendingOperationCount(), 0);
    QCOMPARE(failed.count(), 3);
}

void LanCatalogClientTest::decodesServerContract()
{
    const QByteArray body = R"json({
      "code": 0,
      "message": "ok",
      "payload": {
        "revision": 7,
        "total": 1,
        "list": [{
          "music_id": "one", "version_tag": "v1", "title": "One",
          "artist": "Artist", "album": "Album", "duration_ms": 120000,
          "stream_url": "https://musicbox.local/media/stream/one",
          "download_url": "https://musicbox.local/media/download/one",
          "file_size": 4096, "content_type": "audio/mpeg",
          "accepts_ranges": true, "etag": "\"v1\""
        }]
      }
    })json";
    LanCatalogSnapshotPage page;
    QString error;
    QVERIFY2(LanCatalogClient::decodeSnapshotPage(body, &page, &error), qPrintable(error));
    QCOMPARE(page.revision, 7);
    QCOMPARE(page.total, 1);
    QCOMPARE(page.entries.constFirst().mediaId, QStringLiteral("one"));
    QVERIFY(page.entries.constFirst().acceptsRanges);
}

void LanCatalogClientTest::rejectsIncompleteRevisionBoundary()
{
    const QByteArray body = R"json({
      "code": 0,
      "message": "ok",
      "payload": {
        "from_revision": 7, "to_revision": 9, "current_revision": 9,
        "has_more": false,
        "changes": [{
          "revision": 8, "sequence": 0, "kind": "remove",
          "music_id": "one", "version_tag": "v1"
        }]
      }
    })json";
    LanCatalogChangesPage page;
    QVERIFY(!LanCatalogClient::decodeChangesPage(body, &page));
}

void LanCatalogClientTest::refusesRequestsWithoutOnlineTrustContext()
{
    FakeLanConnectionService service;
    LanServerCandidate candidate;
    candidate.serverId = QStringLiteral("server-a");
    candidate.displayName = QStringLiteral("Server");
    candidate.protocolVersion = 1;
    candidate.addresses = {QUrl(QStringLiteral("https://127.0.0.1:9001"))};
    service.values = {candidate};
    LanCatalogClient client(&service);
    QSignalSpy failures(&client, &LanCatalogClient::failed);
    client.fetchSnapshot(candidate.serverId);
    QCOMPARE(failures.size(), 1);
    QCOMPARE(failures.constFirst().at(0).toString(), candidate.serverId);
}

QTEST_GUILESS_MAIN(LanCatalogClientTest)
#include "tst_lancatalogclient.moc"
