#include "websocketprotocol.h"

#include <QDateTime>
#include <QUuid>

WebSocketProtocol::Request WebSocketProtocol::makeRequest(const QString& type, const QJsonObject& payload)
{
    Request request;
    request.requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.message.insert(QStringLiteral("type"), type);
    request.message.insert(QStringLiteral("request_id"), request.requestId);
    request.message.insert(QStringLiteral("timestamp"), static_cast<qint64>(QDateTime::currentSecsSinceEpoch()));
    request.message.insert(QStringLiteral("payload"), payload);
    return request;
}

WebSocketProtocol::Envelope WebSocketProtocol::parseEnvelope(const QJsonObject& message)
{
    Envelope envelope;
    envelope.type = message.value(QStringLiteral("type")).toString();
    envelope.requestId = message.value(QStringLiteral("request_id")).toString();
    envelope.code = message.value(QStringLiteral("code")).toInt(5000);
    envelope.payload = message.value(QStringLiteral("payload")).toObject();
    envelope.message = message.value(QStringLiteral("message")).toString();
    return envelope;
}
