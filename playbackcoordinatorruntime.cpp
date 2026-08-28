#include "playbackcoordinator.h"

#include "media_cache/mediacachegateway.h"
#include "media_cache/nexttrackprefetcher.h"
#include "runtimeconfig.h"
#include "vlcplaybackbackend.h"

PlaybackCoordinator::PlaybackCoordinator(QObject* parent)
    : PlaybackCoordinator(
          new DefaultMediaSourceResolver(),
          new VlcPlaybackBackend(),
          parent)
{
    m_resolver->setParent(this);
    m_backend->setParent(this);
    m_cacheGateway = new MediaCacheGateway(this);
    connectCacheGateway();
    m_cacheGateway->start(
        QtMusicRuntime::mediaCacheConfig());
    auto* prefetchResolver =
        new DefaultMediaSourceResolver();
    m_prefetcher =
        new NextTrackPrefetcher(
            prefetchResolver,
            m_cacheGateway,
            this);
    prefetchResolver->setParent(m_prefetcher);
}

void PlaybackCoordinator::setLanConnectionService(
    ILanConnectionService* service)
{
    if (auto* resolver = qobject_cast<DefaultMediaSourceResolver*>(
            m_resolver))
    {
        resolver->setLanConnectionService(service);
    }
    if (m_prefetcher)
    {
        m_prefetcher->setLanConnectionService(service);
    }
}
