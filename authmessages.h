#ifndef AUTHMESSAGES_H
#define AUTHMESSAGES_H

#include "music.h"
#include "websocketprotocol.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace AuthMessages
{

struct AuthResult
{
    bool handled = false;
    bool matchesRequest = false;
    bool ok = false;
    bool login = false;
    bool registration = false;
    QString errorMessage;
    QString token;
    QString nickname;
    QString username;
    QString userId;
};

struct FavoriteListResult
{
    bool handled = false;
    bool matchesRequest = false;
    bool ok = false;
    bool favoriteScope = false;
    QString errorMessage;
    QJsonArray list;
};

QString loginRequestType();
QString registerRequestType();
QString favoriteListRequestType();
QString favoriteAddRequestType();
QString favoriteRemoveRequestType();
QString favoriteMutationRequestType(bool isLike);

QJsonObject loginPayload(const QString& username, const QString& password);
QJsonObject registerPayload(const QString& username,
                            const QString& password,
                            const QString& nickname,
                            const QString& email,
                            const QString& phone);
QJsonObject favoriteListPayload(const QString& userId,
                                const QString& token,
                                int limit = 5000,
                                int offset = 0);
QJsonObject favoriteMutationPayload(const Music& music,
                                    const QString& userId,
                                    const QString& token);

AuthResult parseAuthResult(const WebSocketProtocol::Envelope& envelope,
                           const QString& pendingRequestId);
FavoriteListResult parseFavoriteListResult(const WebSocketProtocol::Envelope& envelope,
                                           const QString& pendingRequestId);
bool isFavoriteMutationResult(const WebSocketProtocol::Envelope& envelope);

}

#endif // AUTHMESSAGES_H
