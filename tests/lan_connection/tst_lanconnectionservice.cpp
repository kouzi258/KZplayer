#include "lan_connection/lanconnectionservice.h"

#include <QtTest>

class LanConnectionServiceTest final : public QObject
{
    Q_OBJECT

private slots:
    void disabledAdapterHasNoCredentials();
    void requestContextRequiresEverySecurityField();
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

QTEST_MAIN(LanConnectionServiceTest)
#include "tst_lanconnectionservice.moc"
