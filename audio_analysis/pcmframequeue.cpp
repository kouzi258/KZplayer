#include "pcmframequeue.h"

#include <QMutexLocker>

namespace AudioAnalysis
{
bool PcmFrameQueue::tryPush(const PcmFrame& frame) noexcept
{
    if (!m_mutex.tryLock())
    {
        m_droppedFrames.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    if (m_size == Capacity)
    {
        m_readIndex = (m_readIndex + 1) % Capacity;
        m_droppedFrames.fetch_add(1, std::memory_order_relaxed);
    }
    else
    {
        ++m_size;
    }

    m_frames[static_cast<std::size_t>(m_writeIndex)] = frame;
    m_writeIndex = (m_writeIndex + 1) % Capacity;
    m_producedFrames.fetch_add(1, std::memory_order_relaxed);
    m_mutex.unlock();
    return true;
}

bool PcmFrameQueue::tryPopNewest(PcmFrame* frame) noexcept
{
    if (!frame)
    {
        return false;
    }

    QMutexLocker locker(&m_mutex);
    if (m_size == 0)
    {
        return false;
    }

    const int newestIndex =
        (m_writeIndex + Capacity - 1) % Capacity;
    *frame = m_frames[static_cast<std::size_t>(newestIndex)];
    if (m_size > 1)
    {
        m_skippedFrames.fetch_add(
            static_cast<quint64>(m_size - 1),
            std::memory_order_relaxed);
    }
    m_readIndex = m_writeIndex;
    m_size = 0;
    return true;
}

void PcmFrameQueue::clear() noexcept
{
    QMutexLocker locker(&m_mutex);
    m_readIndex = 0;
    m_writeIndex = 0;
    m_size = 0;
}

quint64 PcmFrameQueue::producedFrames() const noexcept
{
    return m_producedFrames.load(std::memory_order_relaxed);
}

quint64 PcmFrameQueue::droppedFrames() const noexcept
{
    return m_droppedFrames.load(std::memory_order_relaxed);
}

quint64 PcmFrameQueue::skippedFrames() const noexcept
{
    return m_skippedFrames.load(std::memory_order_relaxed);
}
}
