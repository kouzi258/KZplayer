#include "vlcanalysistap.h"

#include "pcmframequeue.h"
#include "vlcruntime.h"

#include <QtGlobal>

#include <vlc/vlc.h>

#include <algorithm>
#include <atomic>
#include <cstring>

namespace AudioAnalysis
{
class VlcAnalysisTap::Impl
{
public:
    static constexpr unsigned SampleRate = 48000;
    static constexpr unsigned Channels = 2;

    static void playCallback(void* opaque,
                             const void* samples,
                             unsigned frameCount,
                             int64_t)
    {
        auto* self = static_cast<Impl*>(opaque);
        if (!self || !self->queue || !samples)
        {
            return;
        }

        const int requestedSamples =
            static_cast<int>(frameCount * Channels);
        const int copiedSamples =
            std::min(requestedSamples, PcmSampleCapacity);
        if (copiedSamples <= 0)
        {
            return;
        }

        PcmFrame frame;
        frame.sessionId =
            self->session.load(std::memory_order_relaxed);
        frame.sampleRate = static_cast<int>(SampleRate);
        frame.channels = static_cast<int>(Channels);
        frame.sampleCount = copiedSamples;
        const quint64 emittedBefore =
            self->emittedFrames.fetch_add(
                frameCount,
                std::memory_order_relaxed);
        frame.presentationTimestampMs =
            self->positionAnchorMs.load(
                std::memory_order_relaxed)
            + static_cast<qint64>(
                emittedBefore * 1000 / SampleRate);
        std::memcpy(frame.samples.data(),
                    samples,
                    static_cast<std::size_t>(copiedSamples)
                        * sizeof(qint16));
        self->queue->tryPush(frame);
    }

    static void pauseCallback(void*, int64_t)
    {
    }

    static void resumeCallback(void*, int64_t)
    {
    }

    static void flushCallback(void*, int64_t)
    {
    }

    static void drainCallback(void*)
    {
    }

    PcmFrameQueue* queue = nullptr;
    libvlc_instance_t* instance = nullptr;
    libvlc_media_player_t* player = nullptr;
    std::atomic<quint64> session{0};
    std::atomic<qint64> positionAnchorMs{0};
    std::atomic<quint64> emittedFrames{0};
};

VlcAnalysisTap::VlcAnalysisTap(PcmFrameQueue* queue,
                               QObject* parent)
    : QObject(parent)
    , d(std::make_unique<Impl>())
{
    d->queue = queue;
    d->instance = queue ? qtMusicVlcInstance() : nullptr;
}

VlcAnalysisTap::~VlcAnalysisTap()
{
    close();
}

bool VlcAnalysisTap::open(quint64 sessionId,
                          const QUrl& mediaUrl,
                          qint64 positionMs)
{
    close();
    if (!d->instance || !d->queue
        || !mediaUrl.isValid() || mediaUrl.isEmpty())
    {
        emit unavailable(
            sessionId,
            QStringLiteral("音频分析旁路无法创建媒体资源。"));
        return false;
    }

    libvlc_media_t* media =
        qtMusicCreateVlcMedia(d->instance, mediaUrl);
    if (!media)
    {
        emit unavailable(
            sessionId,
            QStringLiteral("音频分析旁路无法打开媒体地址。"));
        return false;
    }

    d->player = libvlc_media_player_new_from_media(media);
    libvlc_media_release(media);
    if (!d->player)
    {
        emit unavailable(
            sessionId,
            QStringLiteral("音频分析旁路无法创建 VLC 实例。"));
        return false;
    }

    d->session.store(sessionId, std::memory_order_relaxed);
    d->positionAnchorMs.store(
        qMax<qint64>(0, positionMs),
        std::memory_order_relaxed);
    d->emittedFrames.store(0, std::memory_order_relaxed);
    libvlc_audio_set_callbacks(
        d->player,
        &Impl::playCallback,
        &Impl::pauseCallback,
        &Impl::resumeCallback,
        &Impl::flushCallback,
        &Impl::drainCallback,
        d.get());
    libvlc_audio_set_format(
        d->player,
        "S16N",
        Impl::SampleRate,
        Impl::Channels);
    if (positionMs > 0)
    {
        libvlc_media_player_set_time(
            d->player,
            qMax<qint64>(0, positionMs));
    }
    return true;
}

bool VlcAnalysisTap::play()
{
    if (!d->player)
    {
        return false;
    }
    if (libvlc_media_player_play(d->player) != 0)
    {
        emit unavailable(
            d->session.load(std::memory_order_relaxed),
            QStringLiteral("音频分析旁路无法启动解码。"));
        return false;
    }
    return true;
}

void VlcAnalysisTap::pause()
{
    if (d->player)
    {
        libvlc_media_player_set_pause(d->player, 1);
    }
}

void VlcAnalysisTap::seek(qint64 positionMs)
{
    if (!d->player)
    {
        return;
    }
    const qint64 boundedPosition = qMax<qint64>(0, positionMs);
    d->positionAnchorMs.store(
        boundedPosition,
        std::memory_order_relaxed);
    d->emittedFrames.store(0, std::memory_order_relaxed);
    libvlc_media_player_set_time(d->player, boundedPosition);
    d->queue->clear();
}

void VlcAnalysisTap::close()
{
    if (d->player)
    {
        libvlc_media_player_stop(d->player);
        libvlc_media_player_release(d->player);
        d->player = nullptr;
    }
    d->session.store(0, std::memory_order_relaxed);
    d->positionAnchorMs.store(0, std::memory_order_relaxed);
    d->emittedFrames.store(0, std::memory_order_relaxed);
    if (d->queue)
    {
        d->queue->clear();
    }
}

bool VlcAnalysisTap::isOpen() const
{
    return d->player != nullptr;
}

quint64 VlcAnalysisTap::sessionId() const
{
    return d->session.load(std::memory_order_relaxed);
}

qint64 VlcAnalysisTap::positionMs() const
{
    if (!d->player)
    {
        return -1;
    }
    return libvlc_media_player_get_time(d->player);
}
}
