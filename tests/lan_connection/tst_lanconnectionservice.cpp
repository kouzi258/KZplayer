#include "lan_connection/lanconnectionservice.h"

#include <QtTest>

#include <memory>

class LanConnectionServiceTest final : public QObject
{
    Q_OBJECT

private slots:
    void disabledAdapterHasNoCredentials();
    void requestContextRequiresEverySecurityField();
    void storedCredentialStaysUnavailableUntilOnline();
};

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

    QCOMPARE(service.state(credential.serverId),
             LanConnectionState::Offline);
    QVERIFY(!service.requestContext(credential.serverId).isValid());
}

QTEST_MAIN(LanConnectionServiceTest)
#include "tst_lanconnectionservice.moc"
