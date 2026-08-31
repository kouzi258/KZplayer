#ifndef ILANREPRESENTATIONCLIENT_H
#define ILANREPRESENTATIONCLIENT_H

#include "lan_connection/lanconnectiontypes.h"
#include "playbackqueue.h"

#include <QObject>
#include <QUrl>

class ILanRepresentationClient : public QObject
{
    Q_OBJECT

public:
    explicit ILanRepresentationClient(QObject* parent = nullptr)
        : QObject(parent)
    {
    }
    ~ILanRepresentationClient() override = default;

    virtual void prepare(quint64 sessionId,
                         const PlaybackQueueItem& item,
                         const LanRequestContext& context) = 0;
    virtual void cancelBefore(quint64 sessionId) = 0;

signals:
    void selected(quint64 sessionId,
                  const QUrl& url,
                  const QString& actualProfile,
                  const QString& message);
    void failed(quint64 sessionId,
                const QString& message);
};

#endif // ILANREPRESENTATIONCLIENT_H
