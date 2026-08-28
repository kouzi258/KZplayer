#ifndef PLAYBACKRECOVERYCONTROLLER_H
#define PLAYBACKRECOVERYCONTROLLER_H

#include "playablemedia.h"

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVector>

enum class PlaybackRecoveryFailureCode
{
    Network,
    Server,
    CacheUnavailable,
    BackendOpen,
    BackendPlayback,
    Authentication,
    Cancelled,
    InvalidSource,
    Other
};

enum class PlaybackRecoveryDecision
{
    Rejected,
    Waiting,
    Duplicate,
    Exhausted
};

struct PlaybackRecoveryPolicy
{
    QVector<int> retryDelaysMs{1000, 3000, 8000};
    qint64 resumeGuardMs = 1500;
};

struct PlaybackRecoveryRequest
{
    PlaybackRecoveryFailureCode failureCode =
        PlaybackRecoveryFailureCode::Other;
    MediaSourceKind sourceKind = MediaSourceKind::Local;
    QUrl sourceUrl;
    quint64 playbackSessionId = 0;
    quint64 queueRevision = 0;
    int queueIndex = -1;
    QString mediaId;
    qint64 resumePositionMs = 0;
    bool recoverable = true;
    bool playbackRequested = true;
};

struct PlaybackRecoveryTicket
{
    quint64 recoveryId = 0;
    quint64 queueRevision = 0;
    int queueIndex = -1;
    QString mediaId;
    int attempt = 0;
    int maxAttempts = 0;
    qint64 resumePositionMs = 0;

    bool isValid() const
    {
        return recoveryId != 0
               && queueIndex >= 0
               && !mediaId.isEmpty()
               && attempt > 0
               && maxAttempts > 0;
    }
};

struct PlaybackRecoverySnapshot
{
    bool active = false;
    bool waiting = false;
    quint64 recoveryId = 0;
    int attempt = 0;
    int maxAttempts = 0;
    int nextRetryDelayMs = 0;
};

Q_DECLARE_METATYPE(PlaybackRecoveryFailureCode)
Q_DECLARE_METATYPE(PlaybackRecoveryDecision)
Q_DECLARE_METATYPE(PlaybackRecoveryRequest)
Q_DECLARE_METATYPE(PlaybackRecoveryTicket)
Q_DECLARE_METATYPE(PlaybackRecoverySnapshot)

class QTimer;

class PlaybackRecoveryController final : public QObject
{
    Q_OBJECT

public:
    explicit PlaybackRecoveryController(
        QObject* parent = nullptr);
    PlaybackRecoveryController(
        const PlaybackRecoveryPolicy& policy,
        QObject* parent = nullptr);

    PlaybackRecoveryDecision considerFailure(
        const PlaybackRecoveryRequest& request);
    void markSucceeded(quint64 recoveryId);
    void cancel();

    PlaybackRecoverySnapshot snapshot() const;
    PlaybackRecoveryTicket currentTicket() const;

    static bool isEligible(
        const PlaybackRecoveryRequest& request);

signals:
    void retryReady(const PlaybackRecoveryTicket& ticket);
    void recoveryChanged(
        const PlaybackRecoverySnapshot& snapshot);
    void recoveryExhausted(
        const PlaybackRecoveryTicket& ticket);

private:
    enum class State
    {
        Idle,
        Waiting,
        Attempting
    };

    void startCycle(const PlaybackRecoveryRequest& request);
    PlaybackRecoveryDecision scheduleNext();
    bool hasSameIdentity(
        const PlaybackRecoveryRequest& request) const;
    void reset(bool publish);
    void publishSnapshot();
    quint64 nextRecoveryId();

    PlaybackRecoveryPolicy m_policy;
    QTimer* m_timer = nullptr;
    State m_state = State::Idle;
    PlaybackRecoveryTicket m_ticket;
    quint64 m_nextRecoveryId = 1;
    int m_scheduledDelayMs = 0;
};

#endif // PLAYBACKRECOVERYCONTROLLER_H
