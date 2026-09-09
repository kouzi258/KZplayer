#ifndef ACCOUNTSYNCTYPES_H
#define ACCOUNTSYNCTYPES_H

#include <QByteArray>
#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QStringList>

enum class AccountSessionState
{
    SignedOut,
    Authenticating,
    SignedIn,
    Refreshing,
    Failed
};

struct AccountSessionSnapshot
{
    QString serverId;
    QString userId;
    QString displayName;
    QStringList roles;
    AccountSessionState state = AccountSessionState::SignedOut;
    QString errorMessage;
};

struct AccountCredential
{
    QString serverId;
    QString userId;
    QString username;
    QString displayName;
    QStringList roles;
    QByteArray accessToken;
    QByteArray refreshToken;
    qint64 accessExpiresAtMs = 0;
    qint64 refreshExpiresAtMs = 0;

    bool hasRefreshCredential() const
    {
        return !serverId.trimmed().isEmpty()
            && !userId.trimmed().isEmpty()
            && !refreshToken.isEmpty()
            && refreshExpiresAtMs > QDateTime::currentMSecsSinceEpoch();
    }

    bool hasUsableAccessToken() const
    {
        return !serverId.trimmed().isEmpty()
            && !userId.trimmed().isEmpty()
            && !accessToken.isEmpty()
            && accessExpiresAtMs > QDateTime::currentMSecsSinceEpoch();
    }
};

Q_DECLARE_METATYPE(AccountSessionState)
Q_DECLARE_METATYPE(AccountSessionSnapshot)
Q_DECLARE_METATYPE(AccountCredential)

#endif // ACCOUNTSYNCTYPES_H
