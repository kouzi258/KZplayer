#include "lan_connection/pinnedrequestpolicy.h"

#include <QNetworkRequest>
#include <QSslSocket>
#include <QTest>

class PinnedRequestPolicyTest final : public QObject
{
    Q_OBJECT

private slots:
    void appliesBearerHeaderForValidContext();
    void ignoresIncompleteContext();
};

void PinnedRequestPolicyTest::appliesBearerHeaderForValidContext()
{
    QNetworkRequest request(
        QUrl(QStringLiteral("https://127.0.0.1/media")));
    LanRequestContext context;
    context.serverId = QStringLiteral("server-a");
    context.bearerToken = QByteArrayLiteral("test-token");
    context.certificateSha256 = QByteArray(32, '\x42');

    PinnedRequestPolicy::applyHeaders(request, context);

    QCOMPARE(
        request.rawHeader(QByteArrayLiteral("Authorization")),
        QByteArrayLiteral("Bearer test-token"));
    QCOMPARE(request.sslConfiguration().peerVerifyMode(),
             QSslSocket::VerifyNone);
}

void PinnedRequestPolicyTest::ignoresIncompleteContext()
{
    QNetworkRequest request(
        QUrl(QStringLiteral("https://127.0.0.1/media")));
    LanRequestContext context;
    context.serverId = QStringLiteral("server-a");
    context.bearerToken = QByteArrayLiteral("test-token");

    PinnedRequestPolicy::applyHeaders(request, context);

    QVERIFY(!request.hasRawHeader(
        QByteArrayLiteral("Authorization")));
}

QTEST_APPLESS_MAIN(PinnedRequestPolicyTest)

#include "tst_pinnedrequestpolicy.moc"
