#ifndef LANREPRESENTATIONCLIENT_H
#define LANREPRESENTATIONCLIENT_H

#include "ilanrepresentationclient.h"

#include <QHash>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

class LanRepresentationClient final : public ILanRepresentationClient
{
    Q_OBJECT

public:
    explicit LanRepresentationClient(QObject* parent = nullptr);

    void prepare(quint64 sessionId,
                 const PlaybackQueueItem& item,
                 const LanRequestContext& context) override;
    void cancelBefore(quint64 sessionId) override;

private:
    struct Pending
    {
        PlaybackQueueItem item;
        LanRequestContext context;
        QNetworkReply* reply = nullptr;
        QTimer* pollTimer = nullptr;
        QTimer* deadline = nullptr;
        bool tlsRejected = false;
        int transportRetries = 0;
        QString tlsError;
    };

    void send(quint64 sessionId);
    void discard(quint64 sessionId);
    void finish(quint64 sessionId, QNetworkReply* reply);

    QNetworkAccessManager* m_network;
    QHash<quint64, Pending> m_pending;
};

#endif // LANREPRESENTATIONCLIENT_H
