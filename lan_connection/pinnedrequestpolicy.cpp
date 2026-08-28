#include "pinnedrequestpolicy.h"

#include <QCryptographicHash>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QSslError>

void PinnedRequestPolicy::applyHeaders(
    QNetworkRequest& request,
    const LanRequestContext& context)
{
    if (!context.isValid())
    {
        return;
    }
    request.setRawHeader(
        QByteArrayLiteral("Authorization"),
        QByteArrayLiteral("Bearer ") + context.bearerToken);
}

void PinnedRequestPolicy::attachTlsGuard(
    QNetworkReply* reply,
    const LanRequestContext& context,
    QObject* lifetime,
    std::function<void(QString)> reject)
{
    if (!reply || !lifetime || !context.isValid())
    {
        return;
    }
    QObject::connect(
        reply,
        &QNetworkReply::sslErrors,
        lifetime,
        [reply, context, reject = std::move(reject)](
            const QList<QSslError>&) {
        const QByteArray observed =
            reply->sslConfiguration()
                .peerCertificate()
                .digest(QCryptographicHash::Sha256);
        if (fingerprintsMatch(
                context.certificateSha256,
                observed))
        {
            reply->ignoreSslErrors();
            return;
        }
        if (reject)
        {
            reject(QStringLiteral(
                "服务器证书与已固定指纹不一致。"));
        }
        reply->abort();
    });
}

bool PinnedRequestPolicy::fingerprintsMatch(
    const QByteArray& expected,
    const QByteArray& observed)
{
    if (expected.size() != 32
        || observed.size() != expected.size())
    {
        return false;
    }
    unsigned char difference = 0;
    for (qsizetype index = 0;
         index < expected.size();
         ++index)
    {
        difference |=
            static_cast<unsigned char>(expected.at(index))
            ^ static_cast<unsigned char>(observed.at(index));
    }
    return difference == 0;
}
