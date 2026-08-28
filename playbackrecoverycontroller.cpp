#include "playbackrecoverycontroller.h"

#include <QTimer>
#include <QtGlobal>

namespace
{
PlaybackRecoveryPolicy normalizedPolicy(
    PlaybackRecoveryPolicy policy)
{
    QVector<int> delays;
    delays.reserve(policy.retryDelaysMs.size());
    for (const int delay : policy.retryDelaysMs)
    {
        delays.append(qMax(0, delay));
    }
    if (delays.isEmpty())
    {
        delays = {1000, 3000, 8000};
    }
    policy.retryDelaysMs = delays;
    policy.resumeGuardMs =
        qMax<qint64>(0, policy.resumeGuardMs);
    return policy;
}

bool isHttpUrl(const QUrl& url)
{
    const QString scheme = url.scheme().toLower();
    return scheme == QStringLiteral("http")
           || scheme == QStringLiteral("https");
}
}

PlaybackRecoveryController::PlaybackRecoveryController(
    QObject* parent)
    : PlaybackRecoveryController(PlaybackRecoveryPolicy(), parent)
{
}

PlaybackRecoveryController::PlaybackRecoveryController(
    const PlaybackRecoveryPolicy& policy,
    QObject* parent)
    : QObject(parent)
    , m_policy(normalizedPolicy(policy))
    , m_timer(new QTimer(this))
{
    m_timer->setSingleShot(true);
    m_timer->setTimerType(Qt::CoarseTimer);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        if (m_state != State::Waiting
            || !m_ticket.isValid())
        {
            return;
        }
        m_state = State::Attempting;
        m_scheduledDelayMs = 0;
        publishSnapshot();
        emit retryReady(m_ticket);
    });
}

PlaybackRecoveryDecision
PlaybackRecoveryController::considerFailure(
    const PlaybackRecoveryRequest& request)
{
    if (!isEligible(request))
    {
        return PlaybackRecoveryDecision::Rejected;
    }

    if (m_state == State::Idle || !hasSameIdentity(request))
    {
        if (m_state != State::Idle)
        {
            reset(true);
        }
        startCycle(request);
        return scheduleNext();
    }

    if (m_state == State::Waiting)
    {
        return PlaybackRecoveryDecision::Duplicate;
    }

    return scheduleNext();
}

void PlaybackRecoveryController::markSucceeded(
    quint64 recoveryId)
{
    if (m_state == State::Idle
        || recoveryId == 0
        || recoveryId != m_ticket.recoveryId)
    {
        return;
    }
    reset(true);
}

void PlaybackRecoveryController::cancel()
{
    if (m_state == State::Idle)
    {
        return;
    }
    reset(true);
}

PlaybackRecoverySnapshot
PlaybackRecoveryController::snapshot() const
{
    PlaybackRecoverySnapshot result;
    result.active = m_state != State::Idle;
    result.waiting = m_state == State::Waiting;
    result.recoveryId = m_ticket.recoveryId;
    result.attempt = m_ticket.attempt;
    result.maxAttempts = m_ticket.maxAttempts;
    result.nextRetryDelayMs =
        m_state == State::Waiting
            ? m_scheduledDelayMs
            : 0;
    return result;
}

PlaybackRecoveryTicket
PlaybackRecoveryController::currentTicket() const
{
    return m_ticket;
}

bool PlaybackRecoveryController::isEligible(
    const PlaybackRecoveryRequest& request)
{
    if (!request.recoverable
        || !request.playbackRequested
        || request.sourceKind != MediaSourceKind::Http
        || !isHttpUrl(request.sourceUrl)
        || request.queueIndex < 0
        || request.mediaId.isEmpty())
    {
        return false;
    }

    switch (request.failureCode)
    {
    case PlaybackRecoveryFailureCode::Network:
    case PlaybackRecoveryFailureCode::Server:
    case PlaybackRecoveryFailureCode::CacheUnavailable:
    case PlaybackRecoveryFailureCode::BackendOpen:
    case PlaybackRecoveryFailureCode::BackendPlayback:
        return true;
    case PlaybackRecoveryFailureCode::Authentication:
    case PlaybackRecoveryFailureCode::Cancelled:
    case PlaybackRecoveryFailureCode::InvalidSource:
    case PlaybackRecoveryFailureCode::Other:
        return false;
    }
    return false;
}

void PlaybackRecoveryController::startCycle(
    const PlaybackRecoveryRequest& request)
{
    m_ticket = PlaybackRecoveryTicket();
    m_ticket.recoveryId = nextRecoveryId();
    m_ticket.queueRevision = request.queueRevision;
    m_ticket.queueIndex = request.queueIndex;
    m_ticket.mediaId = request.mediaId;
    m_ticket.maxAttempts =
        static_cast<int>(m_policy.retryDelaysMs.size());
    m_ticket.resumePositionMs = qMax<qint64>(
        0,
        request.resumePositionMs - m_policy.resumeGuardMs);
    m_state = State::Attempting;
}

PlaybackRecoveryDecision
PlaybackRecoveryController::scheduleNext()
{
    if (m_ticket.attempt >= m_ticket.maxAttempts)
    {
        const PlaybackRecoveryTicket exhausted = m_ticket;
        reset(true);
        emit recoveryExhausted(exhausted);
        return PlaybackRecoveryDecision::Exhausted;
    }

    ++m_ticket.attempt;
    m_state = State::Waiting;
    const int delay =
        m_policy.retryDelaysMs.at(m_ticket.attempt - 1);
    m_scheduledDelayMs = delay;
    m_timer->start(delay);
    publishSnapshot();
    return PlaybackRecoveryDecision::Waiting;
}

bool PlaybackRecoveryController::hasSameIdentity(
    const PlaybackRecoveryRequest& request) const
{
    return m_ticket.queueRevision == request.queueRevision
           && m_ticket.queueIndex == request.queueIndex
           && m_ticket.mediaId == request.mediaId;
}

void PlaybackRecoveryController::reset(bool publish)
{
    m_timer->stop();
    m_state = State::Idle;
    m_ticket = PlaybackRecoveryTicket();
    m_scheduledDelayMs = 0;
    if (publish)
    {
        publishSnapshot();
    }
}

void PlaybackRecoveryController::publishSnapshot()
{
    emit recoveryChanged(snapshot());
}

quint64 PlaybackRecoveryController::nextRecoveryId()
{
    const quint64 result = m_nextRecoveryId++;
    if (m_nextRecoveryId == 0)
    {
        m_nextRecoveryId = 1;
    }
    return result == 0 ? nextRecoveryId() : result;
}
