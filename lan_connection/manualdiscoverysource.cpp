#include "manualdiscoverysource.h"
#include "interface/LanServerAddress.h"

#include <QCryptographicHash>

ManualLanDiscoverySource::ManualLanDiscoverySource(
    QObject* parent)
    : LanDiscoverySource(parent)
{
}

QUrl ManualLanDiscoverySource::normalizeAddress(
    const QString& address,
    QString* errorMessage)
{
    const auto url = normalizedLanServerAddress(address);
    if (url.isEmpty() && errorMessage)
        *errorMessage = tr("请输入主机名或 HTTPS 地址，不含路径、账号或查询参数");
    return url;
}

void ManualLanDiscoverySource::addAddress(
    const QString& address)
{
    QString error;
    const QUrl url = normalizeAddress(address, &error);
    if (url.isEmpty())
    {
        emit discoveryWarning(error);
        return;
    }
    const QString identity = QStringLiteral("manual:")
        + QString::fromLatin1(QCryptographicHash::hash(
              url.toString(QUrl::FullyEncoded).toUtf8(),
              QCryptographicHash::Sha256).toHex());
    LanServerCandidate candidate;
    candidate.serverId = identity;
    candidate.displayName = url.host();
    candidate.addresses = {url};
    candidate.protocolVersion = 1;
    candidate.expiresAtUtc = QDateTime::currentDateTimeUtc().addYears(10);
    emit candidateUpserted(candidate);
}

void ManualLanDiscoverySource::start()
{
    m_started = true;
}

void ManualLanDiscoverySource::stop()
{
    m_started = false;
}
