#include "media_cache/nexttrackprefetcher.h"

#include "media_cache/mediacachegateway.h"

NextTrackPrefetcher::NextTrackPrefetcher(
    IMediaSourceResolver* resolver,
    MediaCacheGateway* gateway,
    QObject* parent)
    : QObject(parent)
    , m_resolver(resolver)
    , m_gateway(gateway)
{
    Q_ASSERT(m_resolver);
    Q_ASSERT(m_gateway);
    connect(m_resolver,
            &IMediaSourceResolver::mediaResolved,
            this,
            &NextTrackPrefetcher::onMediaResolved);
    connect(m_resolver,
            &IMediaSourceResolver::resolveFailed,
            this,
            &NextTrackPrefetcher::onResolveFailed);
}

NextTrackPrefetcher::~NextTrackPrefetcher()
{
    cancel();
}

void NextTrackPrefetcher::setLanConnectionService(
    ILanConnectionService* service)
{
    if (auto* resolver = qobject_cast<DefaultMediaSourceResolver*>(
            m_resolver))
    {
        resolver->setLanConnectionService(service);
    }
}

void NextTrackPrefetcher::schedule(
    quint64 generation,
    const PlaybackQueueItem& item)
{
    cancel();
    const QString scheme = item.url.scheme().toLower();
    if (generation == 0
        || !item.url.isValid()
        || (scheme != QStringLiteral("http")
            && scheme != QStringLiteral("https")))
    {
        return;
    }

    m_generation = generation;
    m_activeRequestId = nextRequestId();
    m_resolver->resolve(m_activeRequestId, item);
}

void NextTrackPrefetcher::cancel()
{
    const quint64 cutoff = nextRequestId();
    m_resolver->cancelBefore(cutoff);
    m_gateway->cancelPrefetch();
    m_activeRequestId = 0;
    m_generation = 0;
}

void NextTrackPrefetcher::onMediaResolved(
    quint64 requestId,
    const PlayableMedia& media)
{
    if (requestId != m_activeRequestId
        || m_generation == 0)
    {
        return;
    }
    const quint64 generation = m_generation;
    m_activeRequestId = 0;
    m_generation = 0;
    m_gateway->prefetchMedia(generation, media);
}

void NextTrackPrefetcher::onResolveFailed(
    quint64 requestId,
    const MediaResolveError&)
{
    if (requestId == m_activeRequestId)
    {
        m_activeRequestId = 0;
        m_generation = 0;
    }
}

quint64 NextTrackPrefetcher::nextRequestId()
{
    quint64 requestId = m_nextRequestId++;
    if (requestId == 0)
    {
        requestId = m_nextRequestId++;
    }
    return requestId;
}
