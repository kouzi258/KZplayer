#ifndef NEXTTRACKPREFETCHER_H
#define NEXTTRACKPREFETCHER_H

#include "mediasourceresolver.h"
#include "playbackqueue.h"

#include <QObject>
#include <QPointer>
#include <QtGlobal>

class MediaCacheGateway;
class ILanConnectionService;

class NextTrackPrefetcher final : public QObject
{
    Q_OBJECT

public:
    NextTrackPrefetcher(
        IMediaSourceResolver* resolver,
        MediaCacheGateway* gateway,
        QObject* parent = nullptr);
    ~NextTrackPrefetcher() override;

    void schedule(quint64 generation,
                  const PlaybackQueueItem& item);
    void cancel();
    void setLanConnectionService(
        ILanConnectionService* service);

private slots:
    void onMediaResolved(quint64 requestId,
                         const PlayableMedia& media);
    void onResolveFailed(
        quint64 requestId,
        const MediaResolveError& error);

private:
    quint64 nextRequestId();

    QPointer<IMediaSourceResolver> m_resolver;
    QPointer<MediaCacheGateway> m_gateway;
    quint64 m_nextRequestId = 1;
    quint64 m_activeRequestId = 0;
    quint64 m_generation = 0;
};

#endif // NEXTTRACKPREFETCHER_H
