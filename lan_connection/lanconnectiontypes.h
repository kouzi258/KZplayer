#ifndef LANCONNECTIONTYPES_H
#define LANCONNECTIONTYPES_H

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QUrl>

enum class LanConnectionState
{
    Disabled,
    Discovering,
    Discovered,
    Connecting,
    PairingRequired,
    PairingCodeRejected,
    Paired,
    Online,
    Offline,
    ProtocolMismatch,
    CertificateMismatch,
    DeviceRevoked,
    ServerUnavailable
};

struct LanServerCandidate
{
    QString serverId;
    QString displayName;
    QList<QUrl> addresses;
    int protocolVersion = 0;
    bool tlsRequired = true;
    QDateTime expiresAtUtc;

    bool isValid() const
    {
        return !serverId.trimmed().isEmpty()
               && !addresses.isEmpty()
               && tlsRequired;
    }
};

struct LanServerCredential
{
    QString serverId;
    QUrl baseUrl;
    QByteArray certificateSha256;
    QString deviceId;
    QByteArray bearerToken;

    bool isValid() const
    {
        return !serverId.trimmed().isEmpty()
               && baseUrl.isValid()
               && baseUrl.scheme() == QStringLiteral("https")
               && certificateSha256.size() == 32
               && !deviceId.trimmed().isEmpty()
               && !bearerToken.isEmpty();
    }
};

struct LanRequestContext
{
    QString serverId;
    QByteArray bearerToken;
    QByteArray certificateSha256;

    bool isValid() const
    {
        return !serverId.trimmed().isEmpty()
               && !bearerToken.isEmpty()
               && certificateSha256.size() == 32;
    }
};

Q_DECLARE_METATYPE(LanConnectionState)
Q_DECLARE_METATYPE(LanServerCandidate)
Q_DECLARE_METATYPE(LanServerCredential)
Q_DECLARE_METATYPE(LanRequestContext)

#endif // LANCONNECTIONTYPES_H
