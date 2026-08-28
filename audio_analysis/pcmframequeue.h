#ifndef PCMFRAMEQUEUE_H
#define PCMFRAMEQUEUE_H

#include "audioanalysisframe.h"

#include <QMutex>

#include <array>
#include <atomic>

namespace AudioAnalysis
{
class PcmFrameQueue final
{
public:
    static constexpr int Capacity = 32;

    bool tryPush(const PcmFrame& frame) noexcept;
    bool tryPopNewest(PcmFrame* frame) noexcept;
    void clear() noexcept;

    quint64 producedFrames() const noexcept;
    quint64 droppedFrames() const noexcept;
    quint64 skippedFrames() const noexcept;

private:
    std::array<PcmFrame, Capacity> m_frames{};
    QMutex m_mutex;
    int m_readIndex = 0;
    int m_writeIndex = 0;
    int m_size = 0;
    std::atomic<quint64> m_producedFrames{0};
    std::atomic<quint64> m_droppedFrames{0};
    std::atomic<quint64> m_skippedFrames{0};
};
}

#endif // PCMFRAMEQUEUE_H
