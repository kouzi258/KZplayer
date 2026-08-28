#include "vlceventmailbox.h"

#include <algorithm>

void VlcEventMailbox::activate(quint64 sessionId,
                               quint64 generation) noexcept
{
    clear();
    m_sessionId.store(sessionId, std::memory_order_relaxed);
    m_generation.store(generation, std::memory_order_relaxed);
    m_accepting.store(true, std::memory_order_release);
}

void VlcEventMailbox::deactivate() noexcept
{
    m_accepting.store(false, std::memory_order_release);
    m_pendingMask.store(VlcNoPendingEvent,
                        std::memory_order_release);
}

void VlcEventMailbox::clear() noexcept
{
    m_accepting.store(false, std::memory_order_release);
    m_pendingMask.store(VlcNoPendingEvent,
                        std::memory_order_release);
    m_drainScheduled.store(false, std::memory_order_release);
    m_state.store(static_cast<int>(VlcEventState::None),
                  std::memory_order_relaxed);
    m_bufferingPercent.store(0, std::memory_order_relaxed);
    m_positionMs.store(-1, std::memory_order_relaxed);
    m_durationMs.store(-1, std::memory_order_relaxed);
    m_sessionId.store(0, std::memory_order_relaxed);
    m_generation.store(0, std::memory_order_relaxed);
    const QMutexLocker locker(&m_audioDeviceMutex);
    m_audioDeviceId.clear();
}

bool VlcEventMailbox::recordState(VlcEventState state) noexcept
{
    if (!isAccepting())
    {
        return false;
    }
    m_state.store(static_cast<int>(state),
                  std::memory_order_relaxed);
    return markPending(VlcStatePending);
}

bool VlcEventMailbox::recordBuffering(int percent) noexcept
{
    if (!isAccepting())
    {
        return false;
    }
    m_bufferingPercent.store(
        std::clamp(percent, 0, 100),
        std::memory_order_relaxed);
    return markPending(VlcBufferingPending);
}

bool VlcEventMailbox::recordPosition(qint64 positionMs) noexcept
{
    if (!isAccepting())
    {
        return false;
    }
    m_positionMs.store(positionMs, std::memory_order_relaxed);
    return markPending(VlcPositionPending);
}

bool VlcEventMailbox::recordDuration(qint64 durationMs) noexcept
{
    if (!isAccepting())
    {
        return false;
    }
    m_durationMs.store(durationMs, std::memory_order_relaxed);
    return markPending(VlcDurationPending);
}

bool VlcEventMailbox::recordEnd() noexcept
{
    return markPending(VlcEndPending);
}

bool VlcEventMailbox::recordError() noexcept
{
    return markPending(VlcErrorPending);
}

bool VlcEventMailbox::recordAudioDevice(const char* deviceId)
{
    if (!isAccepting())
    {
        return false;
    }
    {
        const QMutexLocker locker(&m_audioDeviceMutex);
        m_audioDeviceId = deviceId ? QByteArray(deviceId) : QByteArray();
    }
    return markPending(VlcAudioDevicePending);
}

bool VlcEventMailbox::requestDrain() noexcept
{
    if (!isAccepting()
        || m_pendingMask.load(std::memory_order_acquire)
               == VlcNoPendingEvent)
    {
        return false;
    }

    bool expected = false;
    return m_drainScheduled.compare_exchange_strong(
        expected,
        true,
        std::memory_order_acq_rel,
        std::memory_order_relaxed);
}

VlcEventSnapshot VlcEventMailbox::takeSnapshot() noexcept
{
    VlcEventSnapshot snapshot;
    snapshot.sessionId =
        m_sessionId.load(std::memory_order_acquire);
    snapshot.generation =
        m_generation.load(std::memory_order_acquire);
    snapshot.pendingMask =
        m_pendingMask.exchange(VlcNoPendingEvent,
                               std::memory_order_acq_rel);
    snapshot.state = static_cast<VlcEventState>(
        m_state.load(std::memory_order_relaxed));
    snapshot.bufferingPercent =
        m_bufferingPercent.load(std::memory_order_relaxed);
    snapshot.positionMs =
        m_positionMs.load(std::memory_order_relaxed);
    snapshot.durationMs =
        m_durationMs.load(std::memory_order_relaxed);
    {
        const QMutexLocker locker(&m_audioDeviceMutex);
        snapshot.audioDeviceId = QString::fromUtf8(m_audioDeviceId);
    }
    return snapshot;
}

bool VlcEventMailbox::completeDrain() noexcept
{
    m_drainScheduled.store(false, std::memory_order_release);
    return requestDrain();
}

bool VlcEventMailbox::isAccepting() const noexcept
{
    return m_accepting.load(std::memory_order_acquire);
}

bool VlcEventMailbox::markPending(VlcPendingEvent event) noexcept
{
    if (!isAccepting())
    {
        return false;
    }
    m_pendingMask.fetch_or(
        static_cast<quint32>(event),
        std::memory_order_release);
    return true;
}
