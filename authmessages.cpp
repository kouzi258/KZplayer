#include "authmessages.h"

#include <QUrl>

namespace
{
const QString LoginRequest = QStringLiteral("user.login");
const QString RegisterRequest = QStringLiteral("user.register");
const QString LoginResult = QStringLiteral("user.login.result");
const QString RegisterResult = QStringLiteral("user.register.result");
const QString FavoriteListRequest = QStringLiteral("user.musicdb.get");
const QString FavoriteListResultType = QStringLiteral("user.musicdb.get.result");
const QString FavoriteAddRequest = QStringLiteral("music.favorite.add");
const QString FavoriteRemoveRequest = QStringLiteral("music.favorite.remove");
const QString FavoriteAddResult = QStringLiteral("music.favorite.add.result");
const QString FavoriteRemoveResult = QStringLiteral("music.favorite.remove.result");
const QString FavoriteScope = QStringLiteral("favorite");
}

QString AuthMessages::loginRequestType()
{
    return LoginRequest;
}

QString AuthMessages::registerRequestType()
{
    return RegisterRequest;
}

QString AuthMessages::favoriteListRequestType()
{
    return FavoriteListRequest;
}

QString AuthMessages::favoriteAddRequestType()
{
    return FavoriteAddRequest;
}

QString AuthMessages::favoriteRemoveRequestType()
{
    return FavoriteRemoveRequest;
}

QString AuthMessages::favoriteMutationRequestType(bool isLike)
{
    return isLike ? favoriteAddRequestType() : favoriteRemoveRequestType();
}

QJsonObject AuthMessages::loginPayload(const QString& username, const QString& password)
{
    QJsonObject payload;
    payload.insert(QStringLiteral("username"), username);
    payload.insert(QStringLiteral("password"), password);
    return payload;
}

QJsonObject AuthMessages::registerPayload(const QString& username,
                                          const QString& password,
                                          const QString& nickname,
                                          const QString& email,
                                          const QString& phone)
{
    QJsonObject payload;
    payload.insert(QStringLiteral("username"), username);
    payload.insert(QStringLiteral("password"), password);
    payload.insert(QStringLiteral("nickname"), nickname);
    payload.insert(QStringLiteral("email"), email);
    payload.insert(QStringLiteral("phone"), phone);
    return payload;
}

QJsonObject AuthMessages::favoriteListPayload(const QString& userId,
                                              const QString& token,
                                              int limit,
                                              int offset)
{
    QJsonObject payload{
        {QStringLiteral("user_id"), userId},
        {QStringLiteral("scope"), FavoriteScope},
        {QStringLiteral("limit"), limit},
        {QStringLiteral("offset"), offset}
    };
    if (!token.trimmed().isEmpty())
    {
        payload.insert(QStringLiteral("token"), token.trimmed());
    }
    return payload;
}

QJsonObject AuthMessages::favoriteMutationPayload(const Music& music,
                                                  const QString& userId,
                                                  const QString& token)
{
    QJsonObject payload;
    payload.insert(QStringLiteral("user_id"), userId);
    payload.insert(QStringLiteral("music_id"), music.getMusicId());
    payload.insert(QStringLiteral("scope"), FavoriteScope);
    payload.insert(QStringLiteral("title"), music.getMusicName());
    payload.insert(QStringLiteral("artist"), music.getMusicSinger());
    payload.insert(QStringLiteral("album"), music.getMusicAlbum());
    payload.insert(QStringLiteral("duration"), music.getMusicDuration());
    payload.insert(QStringLiteral("stream_url"), music.getMusicUrl().toString(QUrl::FullyEncoded));
    payload.insert(QStringLiteral("music_url"), music.getMusicUrl().toString(QUrl::FullyEncoded));
    payload.insert(QStringLiteral("download_url"), music.getDownloadUrl());
    payload.insert(QStringLiteral("cover_url"), music.getCoverUrl());
    payload.insert(QStringLiteral("lyric_url"), music.getLyricUrl());
    payload.insert(QStringLiteral("quality"), music.getQuality());
    if (!token.trimmed().isEmpty())
    {
        payload.insert(QStringLiteral("token"), token.trimmed());
    }
    return payload;
}

AuthMessages::AuthResult AuthMessages::parseAuthResult(const WebSocketProtocol::Envelope& envelope,
                                                       const QString& pendingRequestId)
{
    AuthResult result;
    result.login = envelope.type == LoginResult;
    result.registration = envelope.type == RegisterResult;
    result.handled = result.login || result.registration;
    if (!result.handled)
    {
        return result;
    }

    result.matchesRequest = !envelope.requestId.isEmpty() && envelope.requestId == pendingRequestId;
    if (!result.matchesRequest)
    {
        return result;
    }

    result.ok = envelope.code == 0;
    result.errorMessage = envelope.message;
    if (!result.ok)
    {
        return result;
    }

    result.token = envelope.payload.value(QStringLiteral("token")).toString();
    result.nickname = envelope.payload.value(QStringLiteral("nickname")).toString();
    result.username = envelope.payload.value(QStringLiteral("username")).toString().trimmed();
    result.userId = envelope.payload.value(QStringLiteral("user_id")).toString().trimmed();
    return result;
}

AuthMessages::FavoriteListResult AuthMessages::parseFavoriteListResult(const WebSocketProtocol::Envelope& envelope,
                                                                       const QString& pendingRequestId)
{
    FavoriteListResult result;
    result.handled = envelope.type == FavoriteListResultType;
    if (!result.handled)
    {
        return result;
    }

    result.matchesRequest = !envelope.requestId.isEmpty() && envelope.requestId == pendingRequestId;
    if (!result.matchesRequest)
    {
        return result;
    }

    result.ok = envelope.code == 0;
    result.errorMessage = envelope.message;
    if (!result.ok)
    {
        return result;
    }

    result.favoriteScope = envelope.payload.value(QStringLiteral("scope")).toString() == FavoriteScope;
    result.list = envelope.payload.value(QStringLiteral("list")).toArray();
    return result;
}

bool AuthMessages::isFavoriteMutationResult(const WebSocketProtocol::Envelope& envelope)
{
    return envelope.type == FavoriteAddResult || envelope.type == FavoriteRemoveResult;
}
