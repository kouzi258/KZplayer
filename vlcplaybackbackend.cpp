#include "vlcplaybackbackend.h"

#include "vlceventbridge.h"
#include "vlcruntime.h"

#include <QDebug>
#include <QTimer>
#include <QtGlobal>

#include <vlc/vlc.h>


class VlcPlaybackBackend::Impl
{
public:
    enum class DeliveryMode
    {
        EventDriven,
        PollingFallback
    };

    libvlc_instance_t* instance = nullptr;
    libvlc_media_player_t* player = nullptr;
    VlcEventBridge* eventBridge = nullptr;
    QTimer* timer = nullptr;
    quint64 sessionId = 0;
    quint64 generation = 0;
    int volume = 20;
    double rate = 1.0;
    bool muted = false;
    PlaybackBackendState state = PlaybackBackendState::Idle;
    DeliveryMode deliveryMode = DeliveryMode::EventDriven;
    int bufferingPercent = -1;
    qint64 lastPositionMs = -1;
    qint64 lastDurationMs = -1;
    bool terminalPublished = false;
    bool errorPublished = false;
    bool playRequested = false;
    AudioOutputKey preferredAudioOutput;
    AudioOutputKey actualAudioOutput;
};

VlcPlaybackBackend::VlcPlaybackBackend(QObject* parent)
    : IPlaybackBackend(parent)
    , d(new Impl)
{
    d->instance = qtMusicVlcInstance();
    d->timer = new QTimer(this);
    d->timer->setTimerType(Qt::CoarseTimer);
    connect(d->timer,
            &QTimer::timeout,
            this,
            &VlcPlaybackBackend::onTimer);
}

VlcPlaybackBackend::~VlcPlaybackBackend()
{
    releasePlayer();
    delete d;
}

bool VlcPlaybackBackend::open(
    quint64 sessionId,
    const PlayableMedia& media)
{
    releasePlayer();
    d->sessionId = sessionId;
    d->terminalPublished = false;
    d->errorPublished = false;
    d->playRequested = false;
    d->bufferingPercent = -1;
    d->lastPositionMs = -1;
    d->lastDurationMs = -1;

    if (!d->instance)
    {
        publishError(QStringLiteral("VLC 播放内核不可用。"),
                     false);
        return false;
    }

    libvlc_media_t* vlcMedia =
        qtMusicCreateVlcMedia(d->instance, media.playbackUrl);
    if (!vlcMedia)
    {
        publishError(QStringLiteral("无法创建媒体资源：%1")
                         .arg(media.playbackUrl.toDisplayString()));
        return false;
    }

    if (media.playbackUrl.scheme() == QStringLiteral("http")
        || media.playbackUrl.scheme() == QStringLiteral("https"))
        libvlc_media_add_option(vlcMedia, ":network-caching=3000");

    d->player = libvlc_media_player_new_from_media(vlcMedia);
    libvlc_media_release(vlcMedia);
    if (!d->player)
    {
        publishError(QStringLiteral("无法创建 VLC 播放器。"));
        return false;
    }

    if (d->preferredAudioOutput.isValid()
        && !d->preferredAudioOutput.systemDefault)
    {
        const QByteArray module =
            d->preferredAudioOutput.outputModuleId.toUtf8();
        const QByteArray device =
            d->preferredAudioOutput.deviceId.toUtf8();
        if (libvlc_audio_output_set(d->player,
                                    module.constData()) == 0)
        {
            libvlc_audio_output_device_set(d->player,
                                           module.constData(),
                                           device.constData());
        }
    }

    d->eventBridge = new VlcEventBridge(
        d->player,
        d->sessionId,
        d->generation,
        this);
    connect(d->eventBridge,
            &VlcEventBridge::snapshotReady,
            this,
            &VlcPlaybackBackend::consumeEventSnapshot);
    if (d->eventBridge->attach())
    {
        d->deliveryMode = Impl::DeliveryMode::EventDriven;
    }
    else
    {
        qWarning()
            << "LibVLC event attachment failed; "
               "using bounded polling fallback.";
        delete d->eventBridge;
        d->eventBridge = nullptr;
        d->deliveryMode = Impl::DeliveryMode::PollingFallback;
    }

    libvlc_audio_set_volume(d->player, d->volume);
    libvlc_audio_set_mute(d->player, d->muted ? 1 : 0);
    publishState(PlaybackBackendState::Stopped);
    emit audioPlayerCreated();
    return true;
}

void VlcPlaybackBackend::play()
{
    if (!d->player)
    {
        publishError(QStringLiteral("当前没有已打开的媒体。"));
        return;
    }

    d->terminalPublished = false;
    d->errorPublished = false;
    if (libvlc_media_player_play(d->player) != 0)
    {
        publishError(QStringLiteral("VLC 无法开始播放当前媒体。"));
        return;
    }
    if (d->rate != 1.0 && libvlc_media_player_set_rate(d->player, float(d->rate)) != 0)
        d->rate = 1.0;
    d->playRequested = true;

    if (d->deliveryMode == Impl::DeliveryMode::EventDriven)
    {
        // Even with callbacks attached, keep a bounded watchdog running in
        // case a seek/track transition loses the Playing or EndReached event.
        d->timer->setInterval(500);
        d->timer->start();
    }
    else
    {
        publishState(PlaybackBackendState::Opening);
        d->timer->setInterval(500);
        d->timer->start();
    }
}

void VlcPlaybackBackend::pause()
{
    if (!d->player)
    {
        publishError(QStringLiteral("当前没有可暂停的媒体。"));
        return;
    }

    d->playRequested = false;
    libvlc_media_player_set_pause(d->player, 1);
    d->timer->stop();
    if (d->deliveryMode == Impl::DeliveryMode::PollingFallback)
    {
        publishState(PlaybackBackendState::Paused);
    }
}

void VlcPlaybackBackend::stop()
{
    d->playRequested = false;
    if (!d->player)
    {
        publishState(PlaybackBackendState::Stopped);
        return;
    }

    // VLC has already stopped decoding after EndReached. Calling stop again
    // on that player can block the UI thread for tens of seconds.
    if (d->state != PlaybackBackendState::Ended)
        libvlc_media_player_stop(d->player);
    d->timer->stop();
    if (d->deliveryMode == Impl::DeliveryMode::PollingFallback)
    {
        publishState(PlaybackBackendState::Stopped);
    }
}

void VlcPlaybackBackend::seek(qint64 positionMs)
{
    if (!d->player)
    {
        publishError(QStringLiteral("当前没有可跳转的媒体。"));
        return;
    }

    libvlc_media_player_set_time(
        d->player,
        qMax<qint64>(0, positionMs));
}

double VlcPlaybackBackend::playbackRate() const
{
    return d->player ? libvlc_media_player_get_rate(d->player) : d->rate;
}

bool VlcPlaybackBackend::setPlaybackRate(double rate)
{
    if (!qIsFinite(rate) || rate < 0.5 || rate > 2.0) return false;
    if (d->player && (libvlc_media_player_set_rate(d->player, float(rate)) != 0
                      || !qFuzzyCompare(double(libvlc_media_player_get_rate(d->player)), rate)))
        return false;
    d->rate = rate;
    return true;
}

void VlcPlaybackBackend::setVolume(int volume)
{
    d->volume = qBound(0, volume, 100);
    if (d->player)
    {
        libvlc_audio_set_volume(d->player, d->volume);
    }
}

void VlcPlaybackBackend::setMuted(bool muted)
{
    d->muted = muted;
    if (d->player)
    {
        libvlc_audio_set_mute(d->player, muted ? 1 : 0);
    }
}

QVector<AudioOutputDevice>
VlcPlaybackBackend::enumerateAudioOutputDevices(
    QString* errorString) const
{
    if (errorString)
    {
        errorString->clear();
    }
    QVector<AudioOutputDevice> devices;
    if (!d->instance)
    {
        if (errorString)
        {
            *errorString = QStringLiteral("VLC 播放内核不可用。");
        }
        return devices;
    }

    libvlc_audio_output_t* outputs =
        libvlc_audio_output_list_get(d->instance);
    if (!outputs)
    {
        if (errorString)
        {
            *errorString = QStringLiteral("VLC 无法枚举音频输出模块。");
        }
        return devices;
    }

    for (libvlc_audio_output_t* output = outputs;
         output;
         output = output->p_next)
    {
        const QString moduleId =
            qtMusicDecodeVlcText(output->psz_name).trimmed();
        if (moduleId.isEmpty())
        {
            continue;
        }
        const QString moduleName =
            qtMusicDecodeVlcText(output->psz_description).trimmed();
        const QByteArray moduleUtf8 = moduleId.toUtf8();
        libvlc_audio_output_device_t* moduleDevices =
            libvlc_audio_output_device_list_get(
                d->instance,
                moduleUtf8.constData());

        for (libvlc_audio_output_device_t* device = moduleDevices;
             device;
             device = device->p_next)
        {
            const QString deviceId =
                qtMusicDecodeVlcText(device->psz_device).trimmed();
            if (deviceId.isEmpty())
            {
                continue;
            }
            QString displayName =
                qtMusicDecodeVlcText(device->psz_description).trimmed();
            if (displayName.isEmpty())
            {
                displayName = deviceId;
            }
            devices.append(AudioOutputDevice{
                AudioOutputKey{moduleId, deviceId, false},
                displayName,
                moduleName.isEmpty() ? moduleId : moduleName,
                true
            });
        }

        if (moduleDevices)
        {
            libvlc_audio_output_device_list_release(moduleDevices);
        }
    }

    libvlc_audio_output_list_release(outputs);
    return devices;
}

bool VlcPlaybackBackend::hasActivePlayer() const
{
    return d->player
           && (d->state == PlaybackBackendState::Opening
               || d->state == PlaybackBackendState::Buffering
               || d->state == PlaybackBackendState::Playing
               || d->state == PlaybackBackendState::Paused);
}

AudioOutputKey VlcPlaybackBackend::actualAudioOutput() const
{
    if (!d->player)
    {
        return d->actualAudioOutput;
    }

    char* rawDevice = libvlc_audio_output_device_get(d->player);
    if (!rawDevice)
    {
        return d->actualAudioOutput;
    }
    const QString deviceId = qtMusicDecodeVlcText(rawDevice).trimmed();
    libvlc_free(rawDevice);
    return resolveAudioOutputKey(deviceId);
}

void VlcPlaybackBackend::setPreferredAudioOutput(
    const AudioOutputKey& key)
{
    d->preferredAudioOutput = key.isValid()
                                  ? key
                                  : AudioOutputKey();
}

AudioOutputApplyResult
VlcPlaybackBackend::applyAudioOutputToActivePlayer(
    const AudioOutputKey& key,
    QString* errorString)
{
    if (errorString)
    {
        errorString->clear();
    }
    if (!d->player || !key.isValid())
    {
        if (errorString)
        {
            *errorString = QStringLiteral("当前没有可切换的 VLC 播放会话。");
        }
        return AudioOutputApplyResult::Rejected;
    }
    if (key.systemDefault)
    {
        if (errorString)
        {
            *errorString = QStringLiteral(
                "恢复系统默认输出需要重建播放会话。");
        }
        return AudioOutputApplyResult::Rejected;
    }

    d->preferredAudioOutput = key;
    const QByteArray deviceId = key.deviceId.toUtf8();
    libvlc_audio_output_device_set(d->player,
                                   nullptr,
                                   deviceId.constData());

    const AudioOutputKey actual = actualAudioOutput();
    if (actual == key)
    {
        publishActualAudioOutput(key.deviceId);
        return AudioOutputApplyResult::Confirmed;
    }
    return AudioOutputApplyResult::Pending;
}

void VlcPlaybackBackend::onTimer()
{
    if (!d->player)
    {
        d->timer->stop();
        return;
    }
    if (d->deliveryMode == Impl::DeliveryMode::EventDriven)
    {
        // EndReached can be lost when VLC coalesces callbacks around a seek or
        // a track transition. Keep the inexpensive state watchdog active while
        // the player is opening/buffering/playing so the queue can advance.
        switch (libvlc_media_player_get_state(d->player))
        {
        case libvlc_Ended:
            publishEnded();
            return;
        case libvlc_Error:
            publishError(QStringLiteral("VLC 播放当前媒体时发生错误。"));
            return;
        case libvlc_Playing:
            if (d->state != PlaybackBackendState::Playing)
            {
                libvlc_media_player_t* const player = d->player;
                const quint64 generation = d->generation;
                const quint64 sessionId = d->sessionId;
                publishBuffering(100);
                if (d->player != player
                    || d->generation != generation
                    || d->sessionId != sessionId)
                    return;
                publishState(PlaybackBackendState::Playing);
            }
            break;
        default:
            break;
        }
        samplePositionAndDuration();
        return;
    }
    pollFallback();
}

void VlcPlaybackBackend::consumeEventSnapshot(
    const VlcEventSnapshot& snapshot)
{
    const auto isCurrentSnapshot = [this, &snapshot]() {
        return d->player
               && d->deliveryMode
                      == Impl::DeliveryMode::EventDriven
               && snapshot.sessionId == d->sessionId
               && snapshot.generation == d->generation;
    };
    if (!isCurrentSnapshot())
    {
        return;
    }

    if (snapshot.has(VlcDurationPending))
    {
        publishDuration(snapshot.durationMs);
        if (!isCurrentSnapshot())
        {
            return;
        }
    }
    if (snapshot.has(VlcPositionPending))
    {
        publishPosition(snapshot.positionMs);
        if (!isCurrentSnapshot())
        {
            return;
        }
    }
    if (snapshot.has(VlcBufferingPending))
    {
        publishBuffering(snapshot.bufferingPercent);
        if (!isCurrentSnapshot())
        {
            return;
        }
    }
    if (snapshot.has(VlcAudioDevicePending))
    {
        publishActualAudioOutput(snapshot.audioDeviceId);
        if (!isCurrentSnapshot())
        {
            return;
        }
    }

    if (snapshot.has(VlcErrorPending))
    {
        publishError(
            QStringLiteral("VLC 播放当前媒体时发生错误。"));
        return;
    }
    if (snapshot.has(VlcEndPending))
    {
        publishEnded();
        return;
    }
    if ((!snapshot.has(VlcStatePending)
         && !snapshot.has(VlcBufferingPending))
        || d->terminalPublished)
    {
        return;
    }

    switch (snapshot.state)
    {
    case VlcEventState::Opening:
        publishState(PlaybackBackendState::Opening);
        break;
    case VlcEventState::Buffering:
        publishState(PlaybackBackendState::Buffering);
        break;
    case VlcEventState::Playing:
        {
            char* rawDevice =
                libvlc_audio_output_device_get(d->player);
            if (rawDevice)
            {
                publishActualAudioOutput(
                    qtMusicDecodeVlcText(rawDevice));
                libvlc_free(rawDevice);
            }
        }
        // A cache-only snapshot retains the last true transport state.
        // Restore Playing when buffering completes even if VLC emits no new
        // Playing event; Paused/Stopped below must never be resumed by cache.
        if (!snapshot.has(VlcBufferingPending))
        {
            publishBuffering(100);
        }
        if (!isCurrentSnapshot())
        {
            return;
        }
        publishState(snapshot.has(VlcBufferingPending)
                             && snapshot.bufferingPercent < 100
                         ? PlaybackBackendState::Buffering
                         : PlaybackBackendState::Playing);
        break;
    case VlcEventState::Paused:
        publishState(PlaybackBackendState::Paused);
        break;
    case VlcEventState::Stopped:
        publishState(PlaybackBackendState::Stopped);
        break;
    case VlcEventState::None:
        break;
    }
}

void VlcPlaybackBackend::samplePositionAndDuration()
{
    if (!d->player)
    {
        return;
    }
    libvlc_media_player_t* const player = d->player;
    const quint64 generation = d->generation;
    const quint64 sessionId = d->sessionId;
    const qint64 position =
        libvlc_media_player_get_time(player);
    const qint64 duration =
        libvlc_media_player_get_length(player);
    publishPosition(position);
    if (d->player != player
        || d->generation != generation
        || d->sessionId != sessionId)
    {
        return;
    }
    publishDuration(duration);
}

void VlcPlaybackBackend::pollFallback()
{
    if (!d->player)
    {
        d->timer->stop();
        return;
    }

    libvlc_media_player_t* const player = d->player;
    const quint64 generation = d->generation;
    const quint64 sessionId = d->sessionId;
    const auto isCurrentPlayer =
        [this, player, generation, sessionId]() {
        return d->player == player
               && d->generation == generation
               && d->sessionId == sessionId
               && d->deliveryMode
                      == Impl::DeliveryMode::PollingFallback;
    };

    switch (libvlc_media_player_get_state(player))
    {
    case libvlc_Opening:
        publishState(PlaybackBackendState::Opening);
        break;
    case libvlc_Buffering:
        publishBuffering(0);
        if (!isCurrentPlayer())
        {
            return;
        }
        publishState(PlaybackBackendState::Buffering);
        break;
    case libvlc_Playing:
        {
            char* rawDevice =
                libvlc_audio_output_device_get(player);
            if (rawDevice)
            {
                publishActualAudioOutput(
                    qtMusicDecodeVlcText(rawDevice));
                libvlc_free(rawDevice);
            }
        }
        publishBuffering(100);
        if (!isCurrentPlayer())
        {
            return;
        }
        publishState(PlaybackBackendState::Playing);
        break;
    case libvlc_Paused:
        publishState(PlaybackBackendState::Paused);
        break;
    case libvlc_Ended:
        publishEnded();
        return;
    case libvlc_Error:
        publishError(
            QStringLiteral("VLC 播放当前媒体时发生错误。"));
        return;
    case libvlc_Stopped:
        publishState(PlaybackBackendState::Stopped);
        break;
    default:
        break;
    }

    if (!isCurrentPlayer())
    {
        return;
    }
    samplePositionAndDuration();
}

void VlcPlaybackBackend::releasePlayer()
{
    if (d->timer)
    {
        d->timer->stop();
    }

    ++d->generation;
    if (d->generation == 0)
    {
        ++d->generation;
    }
    if (d->eventBridge)
    {
        d->eventBridge->detach();
    }
    if (d->player)
    {
        if (d->state != PlaybackBackendState::Ended)
        {
            libvlc_media_player_stop(d->player);
        }
        libvlc_media_player_release(d->player);
        d->player = nullptr;
    }
    if (d->eventBridge)
    {
        d->eventBridge->deleteLater();
    }
    d->eventBridge = nullptr;
    d->state = PlaybackBackendState::Idle;
    d->terminalPublished = false;
    d->errorPublished = false;
    d->playRequested = false;
    d->bufferingPercent = -1;
    d->lastPositionMs = -1;
    d->lastDurationMs = -1;
    d->actualAudioOutput = {};
}

void VlcPlaybackBackend::publishPosition(qint64 positionMs)
{
    if (positionMs < 0 || positionMs == d->lastPositionMs)
    {
        return;
    }
    d->lastPositionMs = positionMs;
    emit positionChanged(d->sessionId, positionMs);
}

void VlcPlaybackBackend::publishDuration(qint64 durationMs)
{
    if (durationMs < 0 || durationMs == d->lastDurationMs)
    {
        return;
    }
    d->lastDurationMs = durationMs;
    emit durationChanged(d->sessionId, durationMs);
}

void VlcPlaybackBackend::publishBuffering(int percent)
{
    const int boundedPercent = qBound(0, percent, 100);
    if (boundedPercent == d->bufferingPercent)
    {
        return;
    }
    d->bufferingPercent = boundedPercent;
    emit bufferingChanged(d->sessionId, boundedPercent);
}

void VlcPlaybackBackend::publishEnded()
{
    if (d->terminalPublished)
    {
        return;
    }
    const quint64 sessionId = d->sessionId;
    d->terminalPublished = true;
    d->playRequested = false;
    d->timer->stop();
    publishState(PlaybackBackendState::Ended);
    emit mediaEnded(sessionId);
}

void VlcPlaybackBackend::publishState(
    PlaybackBackendState state)
{
    if (d->terminalPublished
        && state != PlaybackBackendState::Ended
        && state != PlaybackBackendState::Failed)
    {
        return;
    }
    const bool changed = d->state != state;
    d->state = state;

    if (d->deliveryMode == Impl::DeliveryMode::EventDriven)
    {
        if (d->playRequested && !d->terminalPublished)
        {
            d->timer->setInterval(500);
            if (!d->timer->isActive())
                d->timer->start();
        }
        else
        {
            d->timer->stop();
        }
    }
    else if (state == PlaybackBackendState::Playing)
    {
        d->timer->setInterval(
            d->deliveryMode == Impl::DeliveryMode::EventDriven
                ? 1000
                : 500);
        if (!d->timer->isActive())
        {
            d->timer->start();
        }
    }
    else if (state == PlaybackBackendState::Opening
             || state == PlaybackBackendState::Buffering)
    {
        d->timer->setInterval(500);
        if (!d->timer->isActive())
        {
            d->timer->start();
        }
    }
    else
    {
        d->timer->stop();
    }

    if (changed)
    {
        emit stateChanged(d->sessionId, state);
    }
}

void VlcPlaybackBackend::publishError(
    const QString& message,
    bool recoverable)
{
    if (d->errorPublished || d->terminalPublished)
    {
        return;
    }
    const quint64 sessionId = d->sessionId;
    d->errorPublished = true;
    d->terminalPublished = true;
    d->playRequested = false;
    d->timer->stop();
    publishState(PlaybackBackendState::Failed);
    emit errorOccurred(
        sessionId,
        PlaybackBackendError{message, recoverable});
}

AudioOutputKey VlcPlaybackBackend::resolveAudioOutputKey(
    const QString& deviceId) const
{
    const QString normalized = deviceId.trimmed();
    if (normalized.isEmpty())
    {
        return {};
    }
    if (d->preferredAudioOutput.systemDefault)
    {
        return AudioOutputKey::systemDefaultKey();
    }
    if (d->preferredAudioOutput.isValid()
        && d->preferredAudioOutput.deviceId == normalized)
    {
        return d->preferredAudioOutput;
    }

    const QVector<AudioOutputDevice> devices =
        enumerateAudioOutputDevices();
    AudioOutputKey match;
    for (const AudioOutputDevice& device : devices)
    {
        if (device.key.deviceId != normalized)
        {
            continue;
        }
        if (match.isValid())
        {
            return {};
        }
        match = device.key;
    }
    return match;
}

void VlcPlaybackBackend::publishActualAudioOutput(
    const QString& deviceId)
{
    const AudioOutputKey key = resolveAudioOutputKey(deviceId);
    if (!key.isValid() || key == d->actualAudioOutput)
    {
        return;
    }
    d->actualAudioOutput = key;
    emit actualAudioOutputChanged(key);
}
