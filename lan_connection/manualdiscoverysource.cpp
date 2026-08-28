#include "manualdiscoverysource.h"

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
    QString value = address.trimmed();
    if (!value.contains(QStringLiteral("://")))
    {
        value.prepend(QStringLiteral("https://"));
    }
    QUrl url(value, QUrl::StrictMode);
    if (!url.isValid()
        || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0
        || url.host().trimmed().isEmpty()
        || !url.userInfo().isEmpty()
        || !url.query().isEmpty()
        || !url.fragment().isEmpty()
        || (url.path() != QStringLiteral("/") && !url.path().isEmpty()))
    {
        if (errorMessage)
        {
            *errorMessage = tr("请输入不含路径、账号或查询参数的 HTTPS 地址");
        }
        return {};
    }
    url.setScheme(QStringLiteral("https"));
    if (url.port() < 0)
    {
        url.setPort(9001);
    }
    url.setPath(QStringLiteral("/"));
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
