#ifndef WEBSOCKETPROTOCOL_H
#define WEBSOCKETPROTOCOL_H

#include <QJsonObject>
#include <QString>

namespace WebSocketProtocol
{

struct Request
{
    QString requestId;
    QJsonObject message;
};

struct Envelope
{
    QString type;
    QString requestId;
    int code = 5000;
    QJsonObject payload;
    QString message;
};

Request makeRequest(const QString& type, const QJsonObject& payload);
Envelope parseEnvelope(const QJsonObject& message);

}

#endif // WEBSOCKETPROTOCOL_H
