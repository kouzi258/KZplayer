#ifndef LANREPRESENTATIONCLIENT_H
#define LANREPRESENTATIONCLIENT_H

#include "ilanrepresentationclient.h"

#include <QHash>

class QNetworkAccessManager;
class QNetworkReply;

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
        QNetworkReply* reply = nullptr;
        bool tlsRejected = false;
        QString tlsError;
    };

    void finish(quint64 sessionId);

    QNetworkAccessManager* m_network;
    QHash<quint64, Pending> m_pending;
};

#endif // LANREPRESENTATIONCLIENT_H
