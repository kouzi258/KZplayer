#ifndef VLCEVENTMAILBOX_H
#define VLCEVENTMAILBOX_H

#include <QMetaType>
#include <QByteArray>
#include <QMutex>
#include <QMutexLocker>
#include <QString>
#include <QtGlobal>

#include <atomic>

enum class VlcEventState
{
    None,
    Opening,
    Buffering,
    Playing,
    Paused,
    Stopped
};

enum VlcPendingEvent : quint32
{
    VlcNoPendingEvent = 0,
    VlcStatePending = 1U << 0,
    VlcBufferingPending = 1U << 1,
    VlcPositionPending = 1U << 2,
    VlcDurationPending = 1U << 3,
    VlcEndPending = 1U << 4,
    VlcErrorPending = 1U << 5,
    VlcAudioDevicePending = 1U << 6
};

struct VlcEventSnapshot
{
    quint64 sessionId = 0;
    quint64 generation = 0;
    quint32 pendingMask = VlcNoPendingEvent;
    VlcEventState state = VlcEventState::None;
    int bufferingPercent = 0;
    qint64 positionMs = -1;
    qint64 durationMs = -1;
    QString audioDeviceId;

    bool has(VlcPendingEvent event) const
    {
        return (pendingMask & static_cast<quint32>(event)) != 0;
    }
};

Q_DECLARE_METATYPE(VlcEventSnapshot)

class VlcEventMailbox final
{
public:
    void activate(quint64 sessionId,
                  quint64 generation) noexcept;
    void deactivate() noexcept;
    void clear() noexcept;

    bool recordState(VlcEventState state) noexcept;
    bool recordBuffering(int percent) noexcept;
    bool recordPosition(qint64 positionMs) noexcept;
    bool recordDuration(qint64 durationMs) noexcept;
    bool recordEnd() noexcept;
    bool recordError() noexcept;
    bool recordAudioDevice(const char* deviceId);

    bool requestDrain() noexcept;
    VlcEventSnapshot takeSnapshot() noexcept;
    bool completeDrain() noexcept;
    bool isAccepting() const noexcept;

private:
    bool markPending(VlcPendingEvent event) noexcept;

    std::atomic<quint64> m_sessionId{0};
    std::atomic<quint64> m_generation{0};
    std::atomic<quint32> m_pendingMask{VlcNoPendingEvent};
    std::atomic<int> m_state{
        static_cast<int>(VlcEventState::None)};
    std::atomic<int> m_bufferingPercent{0};
    std::atomic<qint64> m_positionMs{-1};
    std::atomic<qint64> m_durationMs{-1};
    QMutex m_audioDeviceMutex;
    QByteArray m_audioDeviceId;
    std::atomic<bool> m_accepting{false};
    std::atomic<bool> m_drainScheduled{false};
};

#endif // VLCEVENTMAILBOX_H
