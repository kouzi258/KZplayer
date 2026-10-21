#include "vlceventbridge.h"

#include <QMetaObject>

#include <vlc/vlc.h>

#include <array>
#include <cmath>

namespace
{
constexpr std::array<libvlc_event_type_t, 10> RequiredEvents = {
    libvlc_MediaPlayerOpening,
    libvlc_MediaPlayerBuffering,
    libvlc_MediaPlayerPlaying,
    libvlc_MediaPlayerPaused,
    libvlc_MediaPlayerStopped,
    libvlc_MediaPlayerEndReached,
    libvlc_MediaPlayerEncounteredError,
    libvlc_MediaPlayerTimeChanged,
    libvlc_MediaPlayerLengthChanged,
    libvlc_MediaPlayerAudioDevice
};
}

VlcEventBridge::VlcEventBridge(
    libvlc_media_player_t* player,
    quint64 sessionId,
    quint64 generation,
    QObject* parent)
    : QObject(parent)
    , m_player(player)
    , m_sessionId(sessionId)
    , m_generation(generation)
{
}

VlcEventBridge::~VlcEventBridge()
{
    detach();
}

bool VlcEventBridge::attach()
{
    if (isAttached())
    {
        return true;
    }
    if (!m_player)
    {
        return false;
    }

    m_eventManager =
        libvlc_media_player_event_manager(m_player);
    if (!m_eventManager)
    {
        return false;
    }

    m_mailbox.activate(m_sessionId, m_generation);
    for (libvlc_event_type_t eventType : RequiredEvents)
    {
        if (libvlc_event_attach(
                m_eventManager,
                eventType,
                &VlcEventBridge::eventCallback,
                this)
            != 0)
        {
            detach();
            return false;
        }
        m_attachedEvents.append(static_cast<int>(eventType));
    }
    return true;
}

void VlcEventBridge::detach()
{
    m_mailbox.deactivate();
    if (m_eventManager)
    {
        for (int eventType : m_attachedEvents)
        {
            libvlc_event_detach(
                m_eventManager,
                static_cast<libvlc_event_type_t>(eventType),
                &VlcEventBridge::eventCallback,
                this);
        }
    }
    m_attachedEvents.clear();
    m_eventManager = nullptr;
    m_mailbox.clear();
}

bool VlcEventBridge::isAttached() const
{
    return m_eventManager
           && m_attachedEvents.size()
                  == static_cast<int>(RequiredEvents.size());
}

void VlcEventBridge::drain()
{
    const VlcEventSnapshot snapshot =
        m_mailbox.takeSnapshot();
    if (snapshot.pendingMask != VlcNoPendingEvent)
    {
        emit snapshotReady(snapshot);
    }

    if (m_mailbox.completeDrain())
    {
        QMetaObject::invokeMethod(
            this,
            &VlcEventBridge::drain,
            Qt::QueuedConnection);
    }
}

void VlcEventBridge::eventCallback(
    const libvlc_event_t* event,
    void* opaque)
{
    auto* bridge = static_cast<VlcEventBridge*>(opaque);
    if (bridge)
    {
        bridge->recordEvent(event);
    }
}

void VlcEventBridge::recordEvent(
    const libvlc_event_t* event)
{
    if (!event || !m_mailbox.isAccepting())
    {
        return;
    }

    bool recorded = false;
    switch (static_cast<libvlc_event_type_t>(event->type))
    {
    case libvlc_MediaPlayerOpening:
        recorded = m_mailbox.recordState(VlcEventState::Opening);
        break;
    case libvlc_MediaPlayerBuffering:
        // Cache progress is independent of transport state. VLC 3 can send
        // 100% after Playing (including after a seek), with no new Playing
        // event afterwards. Keep the last real transport state in the mailbox.
        recorded =
            m_mailbox.recordBuffering(
                static_cast<int>(std::lround(
                    event->u.media_player_buffering.new_cache)));
        break;
    case libvlc_MediaPlayerPlaying:
        recorded = m_mailbox.recordState(VlcEventState::Playing);
        break;
    case libvlc_MediaPlayerPaused:
        recorded = m_mailbox.recordState(VlcEventState::Paused);
        break;
    case libvlc_MediaPlayerStopped:
        recorded = m_mailbox.recordState(VlcEventState::Stopped);
        break;
    case libvlc_MediaPlayerEndReached:
        recorded = m_mailbox.recordEnd();
        break;
    case libvlc_MediaPlayerEncounteredError:
        recorded = m_mailbox.recordError();
        break;
    case libvlc_MediaPlayerTimeChanged:
        recorded = m_mailbox.recordPosition(
            event->u.media_player_time_changed.new_time);
        break;
    case libvlc_MediaPlayerLengthChanged:
        recorded = m_mailbox.recordDuration(
            event->u.media_player_length_changed.new_length);
        break;
    case libvlc_MediaPlayerAudioDevice:
        recorded = m_mailbox.recordAudioDevice(
            event->u.media_player_audio_device.device);
        break;
    default:
        break;
    }

    if (recorded)
    {
        scheduleDrain();
    }
}

void VlcEventBridge::scheduleDrain()
{
    if (m_mailbox.requestDrain())
    {
        QMetaObject::invokeMethod(
            this,
            &VlcEventBridge::drain,
            Qt::QueuedConnection);
    }
}
