#include "lan_connection/lanconnectionservice.h"

#include <QtTest>
#include <QTcpServer>

#include <memory>

class LanConnectionServiceTest final : public QObject
{
    Q_OBJECT

private slots:
    void forgetCancelsOnlyTheSelectedServer();
    void connectingObserverCanCancel();
    void repeatedDiscoveryPreservesState();
    void disabledAdapterHasNoCredentials();
    void requestContextRequiresEverySecurityField();
    void storedCredentialStaysUnavailableUntilOnline();
};

void LanConnectionServiceTest::forgetCancelsOnlyTheSelectedServer()
{
    QTcpServer a, b;
    QVERIFY(a.listen(QHostAddress::LocalHost));
    QVERIFY(b.listen(QHostAddress::LocalHost));
    LanConnectionService service(std::make_unique<EphemeralLanCredentialStore>());
    service.addManualAddress(QStringLiteral("127.0.0.1:%1").arg(a.serverPort()));
    service.addManualAddress(QStringLiteral("127.0.0.1:%1").arg(b.serverPort()));
    const auto servers = service.candidates();
    QCOMPARE(servers.size(), 2);
    const auto first = servers.first().serverId;
    const auto second = servers.last().serverId;
    service.connectToServer(first);
    service.connectToServer(second);
    QCOMPARE(service.pendingOperationCount(), 2);
    service.forget(first);
    QCOMPARE(service.pendingOperationCount(), 1);
    QCOMPARE(service.state(first), LanConnectionState::Discovered);
    QCOMPARE(service.state(second), LanConnectionState::Connecting);
    service.cancelPendingOperations();
    QCOMPARE(service.pendingOperationCount(), 0);
    QCOMPARE(service.state(first), LanConnectionState::Discovered);
}

void LanConnectionServiceTest::connectingObserverCanCancel()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    LanConnectionService service(std::make_unique<EphemeralLanCredentialStore>());
    service.addManualAddress(QStringLiteral("127.0.0.1:%1").arg(server.serverPort()));
    const auto id = service.candidates().first().serverId;
    connect(&service, &LanConnectionService::connectionStateChanged, &service,
            [&service](const QString&, LanConnectionState state) {
        if (state == LanConnectionState::Connecting) service.cancelPendingOperations();
    });
    service.connectToServer(id);
    QCOMPARE(service.pendingOperationCount(), 0);
    QCOMPARE(service.state(id), LanConnectionState::Discovered);
}

void LanConnectionServiceTest::repeatedDiscoveryPreservesState()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    LanConnectionService service(std::make_unique<EphemeralLanCredentialStore>());
    const auto address = QStringLiteral("127.0.0.1:%1").arg(server.serverPort());
    service.addManualAddress(address);
    const auto id = service.candidates().first().serverId;
    service.connectToServer(id);
    service.addManualAddress(address);
    QCOMPARE(service.candidates().size(), 1);
    QCOMPARE(service.state(id), LanConnectionState::Connecting);
    service.cancelPendingOperations();
}

void LanConnectionServiceTest::disabledAdapterHasNoCredentials()
{
    DisabledLanConnectionService service;
    QCOMPARE(service.state(QStringLiteral("server")),
             LanConnectionState::Disabled);
    QVERIFY(service.candidates().isEmpty());
    QVERIFY(!service.requestContext(QStringLiteral("server")).isValid());
}

void LanConnectionServiceTest::requestContextRequiresEverySecurityField()
{
    LanRequestContext context;
    context.serverId = QStringLiteral("server");
    context.bearerToken = QByteArrayLiteral("token");
    context.certificateSha256 = QByteArray(32, '\x42');
    QVERIFY(context.isValid());
    context.bearerToken.clear();
    QVERIFY(!context.isValid());
}

void LanConnectionServiceTest::storedCredentialStaysUnavailableUntilOnline()
{
    auto store = std::make_unique<EphemeralLanCredentialStore>();
    LanServerCredential credential;
    credential.serverId = QStringLiteral("server-a");
    credential.baseUrl = QUrl(QStringLiteral("https://127.0.0.1:9001"));
    credential.certificateSha256 = QByteArray(32, '\x31');
    credential.deviceId = QStringLiteral("device-a");
    credential.bearerToken = QByteArrayLiteral("token-a");
    QVERIFY(store->save(credential));

    LanConnectionService service(std::move(store), 1);
    service.addManualAddress(QStringLiteral("127.0.0.1:9001"));
    QCOMPARE(service.candidates().size(), 1);
    QCOMPARE(service.state(credential.serverId),
             LanConnectionState::Offline);
    QVERIFY(!service.requestContext(credential.serverId).isValid());
}

QTEST_MAIN(LanConnectionServiceTest)
#include "tst_lanconnectionservice.moc"
