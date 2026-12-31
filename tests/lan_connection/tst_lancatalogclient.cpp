#include "interface/ILanConnectionService.h"
#include "lan_connection/lancatalogclient.h"

#include "lan_connection/lanlibraryruntime.h"
#include "library_core/librarycore.h"

#include <QTemporaryDir>
#include <QSignalSpy>
#include <QTest>
#include <QTcpServer>

class FakeLanConnectionService final : public ILanConnectionService
{
public:
    QList<LanServerCandidate> candidates() const override { return values; }
    int pendingOperationCount() const override { return 0; }
    LanConnectionState state(const QString& id) const override { return states.value(id, currentState); }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString& id) override { states[id] = LanConnectionState::Discovered; notify(); }
    LanRequestContext requestContext(const QString& id) const override {
        auto value = context;
        if (states.contains(id)) value.serverId = id;
        return value;
    }
    QByteArray observedFingerprint(const QString&) const override { return {}; }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject*, std::function<void()> fn) override { notify = std::move(fn); }

    QHash<QString, LanConnectionState> states;
    std::function<void()> notify;

    QList<LanServerCandidate> values;
    LanConnectionState currentState = LanConnectionState::Offline;
    LanRequestContext context;
};

class LanCatalogClientTest final : public QObject
{
    Q_OBJECT

private slots:
    void syncFollowsServerLifetime();
    void decodesServerContract();
    void preservesIntegerPageCursors();
    void rejectsIncompleteRevisionBoundary();
    void refusesRequestsWithoutOnlineTrustContext();
    void cancelsBothCatalogRequestKindsAndCanRetry();
};

void LanCatalogClientTest::syncFollowsServerLifetime()
{
    QTemporaryDir dir;
    LibraryOpenOptions options;
    options.databasePath = dir.filePath("library.db");
    LibraryCore library;
    QVERIFY(library.open(options).isReady());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    FakeLanConnectionService connections;
    for (const QString& id : QStringList{"a", "b"}) {
        LanServerCandidate item;
        item.serverId = id;
        item.protocolVersion = 1;
        item.addresses = {QUrl(QString("https://127.0.0.1:%1").arg(server.serverPort()))};
        connections.values.append(item);
        connections.states[id] = LanConnectionState::Online;
    }
    connections.context.bearerToken = "token";
    connections.context.certificateSha256 = QByteArray(32, 'x');
    LanLibraryRuntime runtime(&connections, &library);
    connections.notify();
    QCOMPARE(runtime.pendingOperationCount(), 2);
    runtime.forget("a");
    QCOMPARE(runtime.pendingOperationCount(), 1);
    QVERIFY(!runtime.lanLibrarySnapshot().syncing);
    QVERIFY(runtime.lanLibrarySnapshot().statusMessage.isEmpty());
    runtime.setActiveServer("b");
    QVERIFY(runtime.lanLibrarySnapshot().syncing);
    connections.states["b"] = LanConnectionState::ServerUnavailable;
    connections.notify();
    QCOMPARE(runtime.pendingOperationCount(), 0);
    QVERIFY(!runtime.lanLibrarySnapshot().syncing);
    QObject owner;
    QVERIFY(runtime.suspendRequests(&owner));
    connections.states["b"] = LanConnectionState::Online;
    connections.notify();
    QCOMPARE(runtime.pendingOperationCount(), 0);
    runtime.resumeRequests(&owner);
    QCOMPARE(runtime.pendingOperationCount(), 1);
    runtime.cancelPendingOperations();
    connections.notify();
    QCOMPARE(runtime.pendingOperationCount(), 0);
    runtime.synchronize("b");
    QCOMPARE(runtime.pendingOperationCount(), 1);
    runtime.cancelPendingOperations();
}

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

void LanCatalogClientTest::preservesIntegerPageCursors()
{
    LanCatalogSnapshotPage page;
    const auto decode = [&](const QByteArray& number) {
        return LanCatalogClient::decodeSnapshotPage(
            R"({"code":0,"payload":{"revision":)" + number + R"(,"total":0,"list":[]}})", &page);
    };
    QVERIFY(decode("9007199254740993"));
    QCOMPARE(page.revision, qint64(9007199254740993LL));
    QVERIFY(!decode("5.25"));
    QVERIFY(!decode("-1"));
    QVERIFY(!decode("1e30"));
    QVERIFY(decode("0"));
    QCOMPARE(page.revision, qint64(0));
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
