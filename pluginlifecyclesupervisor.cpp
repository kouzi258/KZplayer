#include "pluginlifecyclesupervisor.h"

#include <QMetaObject>
#include <QPointer>
#include <QThread>
#include <QTimer>

#include <exception>
#include <utility>

namespace
{
using Transition = std::pair<PluginLifecycleState, PluginLifecycleState>;

constexpr Transition legalTransitions[] = {
    {PluginLifecycleState::Discovered, PluginLifecycleState::Loaded},
    {PluginLifecycleState::Discovered, PluginLifecycleState::Staging},
    {PluginLifecycleState::Discovered, PluginLifecycleState::Disabled},
    {PluginLifecycleState::Discovered, PluginLifecycleState::Failed},
    {PluginLifecycleState::Loaded, PluginLifecycleState::Initialized},
    {PluginLifecycleState::Loaded, PluginLifecycleState::Unloading},
    {PluginLifecycleState::Loaded, PluginLifecycleState::Failed},
    {PluginLifecycleState::Loaded, PluginLifecycleState::Disabled},
    {PluginLifecycleState::Initialized, PluginLifecycleState::Starting},
    {PluginLifecycleState::Initialized, PluginLifecycleState::Unloading},
    {PluginLifecycleState::Initialized, PluginLifecycleState::RollingBack},
    {PluginLifecycleState::Initialized, PluginLifecycleState::Failed},
    {PluginLifecycleState::Starting, PluginLifecycleState::Started},
    {PluginLifecycleState::Starting, PluginLifecycleState::RollingBack},
    {PluginLifecycleState::Starting, PluginLifecycleState::Failed},
    {PluginLifecycleState::Started, PluginLifecycleState::Quiescing},
    {PluginLifecycleState::Started, PluginLifecycleState::Stopping},
    {PluginLifecycleState::Started, PluginLifecycleState::Failed},
    {PluginLifecycleState::Staging, PluginLifecycleState::Initialized},
    {PluginLifecycleState::Staging, PluginLifecycleState::RollingBack},
    {PluginLifecycleState::Staging, PluginLifecycleState::Failed},
    {PluginLifecycleState::Quiescing, PluginLifecycleState::Stopping},
    {PluginLifecycleState::Quiescing, PluginLifecycleState::RollingBack},
    {PluginLifecycleState::Quiescing, PluginLifecycleState::Failed},
    {PluginLifecycleState::Stopping, PluginLifecycleState::Stopped},
    {PluginLifecycleState::Stopping, PluginLifecycleState::Failed},
    {PluginLifecycleState::Stopped, PluginLifecycleState::Starting},
    {PluginLifecycleState::Stopped, PluginLifecycleState::Unloading},
    {PluginLifecycleState::Stopped, PluginLifecycleState::Disabled},
    {PluginLifecycleState::Stopped, PluginLifecycleState::Failed},
    {PluginLifecycleState::Unloading, PluginLifecycleState::Discovered},
    {PluginLifecycleState::Unloading, PluginLifecycleState::Disabled},
    {PluginLifecycleState::Unloading, PluginLifecycleState::Failed},
    {PluginLifecycleState::RollingBack, PluginLifecycleState::Discovered},
    {PluginLifecycleState::RollingBack, PluginLifecycleState::Started},
    {PluginLifecycleState::RollingBack, PluginLifecycleState::Failed},
    {PluginLifecycleState::Failed, PluginLifecycleState::Stopping},
    {PluginLifecycleState::Failed, PluginLifecycleState::Unloading},
    {PluginLifecycleState::Failed, PluginLifecycleState::Discovered},
    {PluginLifecycleState::Failed, PluginLifecycleState::Disabled},
    {PluginLifecycleState::Disabled, PluginLifecycleState::Discovered}
};

bool upgradeCallbacksComplete(const PluginLifecycleCallbacks& callbacks)
{
    return callbacks.stageCandidate
        && callbacks.startCandidate
        && callbacks.stopActive
        && callbacks.unloadActive
        && callbacks.commitCandidate
        && callbacks.rollbackCandidate;
}

template<typename Callable>
bool invokeParticipantMethod(const QPointer<QObject>& participantObject,
                             QThread* expectedThread,
                             const QString& method,
                             Callable&& callable,
                             QString* error)
{
    QObject* object = participantObject.data();
    if (!object)
    {
        if (error)
        {
            *error = QStringLiteral(
                "Plugin lifecycle participant was destroyed.");
        }
        return false;
    }
    if (object->thread() != expectedThread)
    {
        if (error)
        {
            *error = QStringLiteral(
                "Plugin lifecycle participant belongs to another thread.");
        }
        return false;
    }
    IPluginLifecycleParticipant* participant =
        qobject_cast<IPluginLifecycleParticipant*>(object);
    if (!participant)
    {
        if (error)
        {
            *error = QStringLiteral(
                "Participant object does not implement the lifecycle interface.");
        }
        return false;
    }

    bool succeeded = true;
    try
    {
        callable(participant);
    }
    catch (const std::exception& exception)
    {
        succeeded = false;
        if (error)
        {
            *error = QStringLiteral("Plugin method %1 threw: %2")
                         .arg(method,
                              QString::fromUtf8(exception.what()));
        }
    }
    catch (...)
    {
        succeeded = false;
        if (error)
        {
            *error = QStringLiteral(
                "Plugin method %1 threw an unknown exception.")
                         .arg(method);
        }
    }
    if (participantObject.isNull())
    {
        if (error)
        {
            *error = QStringLiteral(
                "Plugin lifecycle participant destroyed itself during %1.")
                         .arg(method);
        }
        return false;
    }
    return succeeded;
}
}

PluginLifecycleSupervisor::PluginLifecycleSupervisor(
    const PluginLifecyclePolicy& policy,
    QObject* parent)
    : QObject(parent),
      m_policy(policy)
{
    m_policy.quiesceTimeoutMs = qMax(0, m_policy.quiesceTimeoutMs);
    m_policy.cancellationGraceMs =
        qMax(0, m_policy.cancellationGraceMs);
    m_policy.pollIntervalMs = qMax(1, m_policy.pollIntervalMs);

    qRegisterMetaType<PluginLifecycleTransition>();
    qRegisterMetaType<PluginLifecycleCompletion>();
}

bool PluginLifecycleSupervisor::requestUpgrade(
    const PluginUpgradeRequest& request)
{
    if (!isOnOwnerThread()
        || request.transactionId == 0
        || request.pluginId.trimmed().isEmpty()
        || hasOperationForPlugin(request.pluginId))
    {
        return false;
    }
    if (!request.participantObject.isNull()
        && (request.participantObject->thread() != thread()
            || !qobject_cast<IPluginLifecycleParticipant*>(
                request.participantObject.data())))
    {
        return false;
    }

    PendingOperation operation;
    operation.kind = OperationKind::Upgrade;
    operation.upgrade = request;
    operation.upgradeParticipantWasPresent =
        !request.participantObject.isNull();
    m_operations.enqueue(operation);
    scheduleNext();
    return true;
}

bool PluginLifecycleSupervisor::requestColdUnload(
    const PluginColdUnloadRequest& request)
{
    if (!isOnOwnerThread()
        || request.transactionId == 0
        || request.callbackSetId == 0
        || request.pluginId.trimmed().isEmpty())
    {
        return false;
    }

    const ColdMergeResult mergeResult = mergeColdUnloadRequest(request);
    if (mergeResult == ColdMergeResult::Merged)
    {
        return true;
    }
    if (mergeResult == ColdMergeResult::Conflict)
    {
        return false;
    }

    PluginColdUnloadRequest normalized = request;
    const QString key = coldOperationKey(request.pluginId,
                                         request.generation);
    const auto finalState = m_finalColdStates.constFind(key);
    if (finalState != m_finalColdStates.constEnd())
    {
        normalized.sourceState = finalState.value();
    }

    PendingOperation operation;
    operation.kind = OperationKind::ColdUnload;
    operation.coldUnload = normalized;
    m_operations.enqueue(operation);
    scheduleNext();
    return true;
}

bool PluginLifecycleSupervisor::forgetGeneration(
    const QString& pluginId,
    quint64 generation)
{
    if (!isOnOwnerThread() || pluginId.trimmed().isEmpty())
    {
        return false;
    }
    return m_finalColdStates.remove(coldOperationKey(pluginId, generation));
}

PluginLifecycleTransitionDecision
PluginLifecycleSupervisor::transitionDecision(
    PluginLifecycleState from,
    PluginLifecycleState to)
{
    if (from == to)
    {
        return {true, false, {}};
    }

    for (const Transition& transition : legalTransitions)
    {
        if (transition.first == from && transition.second == to)
        {
            return {true, true, {}};
        }
    }

    return {
        false,
        false,
        QStringLiteral("Illegal lifecycle transition %1 -> %2.")
            .arg(static_cast<int>(from))
            .arg(static_cast<int>(to))
    };
}

bool PluginLifecycleSupervisor::isTransitionAllowed(
    PluginLifecycleState from,
    PluginLifecycleState to)
{
    return transitionDecision(from, to).allowed;
}

void PluginLifecycleSupervisor::scheduleNext()
{
    if (m_active || m_nextScheduled || m_operations.isEmpty())
    {
        return;
    }

    m_nextScheduled = true;
    QMetaObject::invokeMethod(this, &PluginLifecycleSupervisor::beginNext,
                              Qt::QueuedConnection);
}

void PluginLifecycleSupervisor::beginNext()
{
    m_nextScheduled = false;
    if (m_active || m_operations.isEmpty())
    {
        return;
    }

    m_active = std::make_unique<ActiveOperation>();
    m_active->operation = m_operations.dequeue();
    m_active->token = m_nextToken++;
    if (m_nextToken == 0)
    {
        m_nextToken = 1;
    }

    const quint64 token = m_active->token;
    if (m_active->operation.kind == OperationKind::Upgrade)
    {
        m_active->activeState =
            m_active->operation.upgrade.sourceState;
        beginUpgrade(token);
        return;
    }

    m_active->activeState =
        m_active->operation.coldUnload.sourceState;
    beginColdUnload(token);
}

void PluginLifecycleSupervisor::beginUpgrade(quint64 token)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    if (!tokenIsActive(token))
    {
        return;
    }

    const PluginUpgradeRequest& request = m_active->operation.upgrade;
    const PluginLifecycleTransitionDecision activeDecision =
        transitionDecision(m_active->activeState,
                           PluginLifecycleState::Quiescing);
    const PluginLifecycleTransitionDecision stagedDecision =
        transitionDecision(m_active->stagedState,
                           PluginLifecycleState::Staging);
    if (!activeDecision.allowed || !stagedDecision.allowed)
    {
        rejectCurrent(!activeDecision.allowed
                          ? activeDecision.error
                          : stagedDecision.error);
        return;
    }
    if (request.participantObject.isNull())
    {
        rejectCurrent(
            m_active->operation.upgradeParticipantWasPresent
                ? QStringLiteral(
                      "Plugin lifecycle participant was destroyed while queued.")
                : QStringLiteral(
                      "Legacy plugin does not implement hot-reload lifecycle."));
        return;
    }
    QString error;
    if (!request.validateActiveGeneration
        || !upgradeCallbacksComplete(request.callbacks))
    {
        rejectCurrent(QStringLiteral(
            "Lifecycle request is missing a manager callback."));
        return;
    }

    const bool activeGenerationValid =
        invokeAction(request.validateActiveGeneration,
                     QStringLiteral("validate active generation"),
                     &error);
    if (self.isNull())
    {
        return;
    }
    if (!activeGenerationValid)
    {
        rejectCurrent(error);
        return;
    }

    bool hotReloadable = false;
    if (!callCanHotReload(&hotReloadable, &error))
    {
        rejectCurrent(error);
        return;
    }
    if (!hotReloadable)
    {
        rejectCurrent(QStringLiteral(
            "Plugin lifecycle participant rejected hot reload."));
        return;
    }

    const bool staged = transition(PluginLifecycleRole::Candidate,
                                   PluginLifecycleState::Staging,
                                   PluginLifecyclePhase::Staging,
                                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!staged)
    {
        rejectCurrent(error);
        return;
    }
    queueStep(token, [this](quint64 activeToken) {
        stageCandidate(activeToken);
    });
}

void PluginLifecycleSupervisor::stageCandidate(quint64 token)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    if (!tokenIsActive(token))
    {
        return;
    }

    QString error;
    const bool candidateStaged =
        invokeAction(m_active->operation.upgrade.callbacks.stageCandidate,
                     QStringLiteral("stage candidate"), &error);
    if (self.isNull())
    {
        return;
    }
    if (!candidateStaged)
    {
        failBeforeQuiesce(error, PluginLifecyclePhase::Staging);
        return;
    }
    const bool candidateInitialized =
        transition(PluginLifecycleRole::Candidate,
                   PluginLifecycleState::Initialized,
                   PluginLifecyclePhase::Staging,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!candidateInitialized)
    {
        failBeforeQuiesce(error, PluginLifecyclePhase::Staging);
        return;
    }
    const bool activeQuiescing =
        transition(PluginLifecycleRole::Active,
                   PluginLifecycleState::Quiescing,
                   PluginLifecyclePhase::Quiescing,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!activeQuiescing)
    {
        failBeforeQuiesce(error, PluginLifecyclePhase::Staging);
        return;
    }

    queueStep(token, [this](quint64 activeToken) {
        beginQuiesce(activeToken);
    });
}

void PluginLifecycleSupervisor::beginQuiesce(quint64 token)
{
    if (!tokenIsActive(token))
    {
        return;
    }

    m_active->quiesceDeadline = QDeadlineTimer(
        m_policy.quiesceTimeoutMs, Qt::PreciseTimer);
    bool accepted = false;
    QString error;
    if (!callBeginQuiesce(m_active->quiesceDeadline, &accepted, &error))
    {
        failBeforeCommit(error, PluginLifecyclePhase::Quiescing);
        return;
    }
    if (!accepted)
    {
        failBeforeCommit(
            QStringLiteral("Plugin refused to begin quiescing."),
            PluginLifecyclePhase::Quiescing);
        return;
    }

    pollQuiesce(token);
}

void PluginLifecycleSupervisor::pollQuiesce(quint64 token)
{
    if (!tokenIsActive(token))
    {
        return;
    }

    int pending = 0;
    QString error;
    if (!callPendingOperationCount(&pending, &error))
    {
        failBeforeCommit(error, PluginLifecyclePhase::Quiescing);
        return;
    }
    if (pending <= 0)
    {
        queueStep(token, [this](quint64 activeToken) {
            startAndCommitCandidate(activeToken);
        });
        return;
    }

    if (!m_active->cancellationIssued
        && m_active->quiesceDeadline.hasExpired())
    {
        m_active->cancellationIssued = true;
        if (!callCancelPendingOperations(&error))
        {
            failBeforeCommit(error, PluginLifecyclePhase::Quiescing);
            return;
        }
        m_active->graceDeadline = QDeadlineTimer(
            m_policy.cancellationGraceMs, Qt::PreciseTimer);

        if (!callPendingOperationCount(&pending, &error))
        {
            failBeforeCommit(error, PluginLifecyclePhase::Quiescing);
            return;
        }
        if (pending <= 0)
        {
            queueStep(token, [this](quint64 activeToken) {
                startAndCommitCandidate(activeToken);
            });
            return;
        }
    }

    if (m_active->cancellationIssued
        && m_active->graceDeadline.hasExpired())
    {
        failBeforeCommit(
            QStringLiteral(
                "Pending operations remained after cancellation grace expired."),
            PluginLifecyclePhase::Quiescing);
        return;
    }

    QTimer::singleShot(
        m_policy.pollIntervalMs,
        this,
        [this, token] {
            if (tokenIsActive(token))
            {
                pollQuiesce(token);
            }
        });
}

void PluginLifecycleSupervisor::startAndCommitCandidate(quint64 token)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    if (!tokenIsActive(token))
    {
        return;
    }

    QString error;
    const bool candidateStarting =
        transition(PluginLifecycleRole::Candidate,
                   PluginLifecycleState::Starting,
                   PluginLifecyclePhase::Starting,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!candidateStarting)
    {
        failBeforeCommit(error, PluginLifecyclePhase::Starting);
        return;
    }
    const bool candidateStartedByManager =
        invokeAction(m_active->operation.upgrade.callbacks.startCandidate,
                     QStringLiteral("start candidate"), &error);
    if (self.isNull())
    {
        return;
    }
    if (!candidateStartedByManager)
    {
        failBeforeCommit(error, PluginLifecyclePhase::Starting);
        return;
    }

    m_active->phase = PluginLifecyclePhase::Committing;
    const bool candidateCommittedByManager =
        invokeAction(m_active->operation.upgrade.callbacks.commitCandidate,
                     QStringLiteral("commit candidate"), &error);
    if (self.isNull())
    {
        return;
    }
    if (!candidateCommittedByManager)
    {
        failBeforeCommit(error, PluginLifecyclePhase::Committing);
        return;
    }

    m_active->candidateCommitted = true;
    const bool candidateStarted =
        transition(PluginLifecycleRole::Candidate,
                   PluginLifecycleState::Started,
                   PluginLifecyclePhase::Committing,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!candidateStarted)
    {
        failCommittedCleanup(error, PluginLifecyclePhase::Committing);
        return;
    }

    queueStep(token, [this](quint64 activeToken) {
        cleanupActiveGeneration(activeToken);
    });
}

void PluginLifecycleSupervisor::cleanupActiveGeneration(quint64 token)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    if (!tokenIsActive(token))
    {
        return;
    }

    QString error;
    const bool activeStopping =
        transition(PluginLifecycleRole::Active,
                   PluginLifecycleState::Stopping,
                   PluginLifecyclePhase::Stopping,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!activeStopping)
    {
        failCommittedCleanup(error, PluginLifecyclePhase::Stopping);
        return;
    }
    const bool activeStoppedByManager =
        invokeAction(m_active->operation.upgrade.callbacks.stopActive,
                     QStringLiteral("stop active generation"), &error);
    if (self.isNull())
    {
        return;
    }
    if (!activeStoppedByManager)
    {
        failCommittedCleanup(error, PluginLifecyclePhase::Stopping);
        return;
    }
    const bool activeStopped =
        transition(PluginLifecycleRole::Active,
                   PluginLifecycleState::Stopped,
                   PluginLifecyclePhase::Stopping,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!activeStopped)
    {
        failCommittedCleanup(error, PluginLifecyclePhase::Stopping);
        return;
    }
    const bool activeUnloading =
        transition(PluginLifecycleRole::Active,
                   PluginLifecycleState::Unloading,
                   PluginLifecyclePhase::Unloading,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!activeUnloading)
    {
        failCommittedCleanup(error, PluginLifecyclePhase::Unloading);
        return;
    }
    const bool activeUnloadedByManager =
        invokeAction(m_active->operation.upgrade.callbacks.unloadActive,
                     QStringLiteral("unload active generation"), &error);
    if (self.isNull())
    {
        return;
    }
    if (!activeUnloadedByManager)
    {
        failCommittedCleanup(error, PluginLifecyclePhase::Unloading);
        return;
    }
    const bool activeDiscovered =
        transition(PluginLifecycleRole::Active,
                   PluginLifecycleState::Discovered,
                   PluginLifecyclePhase::Unloading,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!activeDiscovered)
    {
        failCommittedCleanup(error, PluginLifecyclePhase::Unloading);
        return;
    }

    completeCurrent();
}

void PluginLifecycleSupervisor::beginColdUnload(quint64 token)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    if (!tokenIsActive(token))
    {
        return;
    }

    PluginColdUnloadRequest& request =
        m_active->operation.coldUnload;
    const auto latestFinalState = m_finalColdStates.constFind(
        coldOperationKey(request.pluginId, request.generation));
    if (latestFinalState != m_finalColdStates.constEnd())
    {
        m_active->activeState = latestFinalState.value();
    }

    if (m_active->activeState == PluginLifecycleState::Discovered)
    {
        if (request.disableAfterUnload)
        {
            QString error;
            const bool disabled =
                transition(PluginLifecycleRole::Active,
                           PluginLifecycleState::Disabled,
                           PluginLifecyclePhase::Complete,
                           {}, &error);
            if (self.isNull())
            {
                return;
            }
            if (!disabled)
            {
                rejectCurrent(error);
                return;
            }
        }
        completeCurrent();
        return;
    }

    if (m_active->activeState == PluginLifecycleState::Disabled)
    {
        completeCurrent();
        return;
    }

    if (m_active->activeState == PluginLifecycleState::Unloading)
    {
        rejectCurrent(QStringLiteral(
            "An unrelated Unloading state cannot authorize another unload."));
        return;
    }

    bool requiresStop = false;
    switch (m_active->activeState)
    {
    case PluginLifecycleState::Started:
        requiresStop = true;
        break;
    case PluginLifecycleState::Stopped:
    case PluginLifecycleState::Loaded:
    case PluginLifecycleState::Initialized:
        break;
    case PluginLifecycleState::Failed:
        if (request.cleanupMode ==
            PluginColdCleanupMode::InferFromState)
        {
            rejectCurrent(QStringLiteral(
                "Failed generation cleanup requires an explicit retry mode."));
            return;
        }
        requiresStop = request.cleanupMode ==
            PluginColdCleanupMode::StopThenUnload;
        break;
    default:
        rejectCurrent(QStringLiteral(
            "Cold cleanup is not legal from the requested lifecycle state."));
        return;
    }

    const PluginLifecycleState firstTarget = requiresStop
        ? PluginLifecycleState::Stopping
        : PluginLifecycleState::Unloading;
    const PluginLifecycleTransitionDecision decision =
        transitionDecision(m_active->activeState, firstTarget);
    if (!decision.allowed)
    {
        rejectCurrent(decision.error);
        return;
    }
    if (!request.noLiveWork || !request.unloadActive
        || (requiresStop && !request.stopActive))
    {
        rejectCurrent(QStringLiteral(
            "Cold unload is missing its no-live-work, stop, or unload callback."));
        return;
    }

    QString error;
    const bool noLiveWork =
        invokeAction(request.noLiveWork,
                     QStringLiteral("verify no live work"), &error);
    if (self.isNull())
    {
        return;
    }
    if (!noLiveWork)
    {
        rejectCurrent(error.isEmpty()
                          ? QStringLiteral("Live work prevents cold unload.")
                          : error);
        return;
    }

    if (requiresStop)
    {
        const bool stopping =
            transition(PluginLifecycleRole::Active,
                       PluginLifecycleState::Stopping,
                       PluginLifecyclePhase::Stopping,
                       {}, &error);
        if (self.isNull())
        {
            return;
        }
        if (!stopping)
        {
            rejectCurrent(error);
            return;
        }
        const bool stoppedByManager =
            invokeAction(request.stopActive,
                         QStringLiteral("cold stop active generation"),
                         &error);
        if (self.isNull())
        {
            return;
        }
        if (!stoppedByManager)
        {
            failColdUnload(error, PluginLifecyclePhase::Stopping);
            return;
        }
        const bool stopped =
            transition(PluginLifecycleRole::Active,
                       PluginLifecycleState::Stopped,
                       PluginLifecyclePhase::Stopping,
                       {}, &error);
        if (self.isNull())
        {
            return;
        }
        if (!stopped)
        {
            failColdUnload(error, PluginLifecyclePhase::Stopping);
            return;
        }
    }

    const bool unloading =
        transition(PluginLifecycleRole::Active,
                   PluginLifecycleState::Unloading,
                   PluginLifecyclePhase::Unloading,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!unloading)
    {
        rejectCurrent(error);
        return;
    }
    const bool unloadedByManager =
        invokeAction(request.unloadActive,
                     QStringLiteral("cold unload generation"), &error);
    if (self.isNull())
    {
        return;
    }
    if (!unloadedByManager)
    {
        failColdUnload(error, PluginLifecyclePhase::Unloading);
        return;
    }
    const bool finalTransition =
        transition(PluginLifecycleRole::Active,
                   request.disableAfterUnload
                       ? PluginLifecycleState::Disabled
                       : PluginLifecycleState::Discovered,
                   PluginLifecyclePhase::Unloading,
                   {}, &error);
    if (self.isNull())
    {
        return;
    }
    if (!finalTransition)
    {
        failColdUnload(error, PluginLifecyclePhase::Unloading);
        return;
    }

    // A disable request can merge synchronously from the final transition
    // signal. Re-read the merged target before completing the transaction.
    if (request.disableAfterUnload
        && m_active->activeState == PluginLifecycleState::Discovered)
    {
        const bool disabled =
            transition(PluginLifecycleRole::Active,
                       PluginLifecycleState::Disabled,
                       PluginLifecyclePhase::Complete,
                       {}, &error);
        if (self.isNull())
        {
            return;
        }
        if (!disabled)
        {
            failColdUnload(error, PluginLifecyclePhase::Complete);
            return;
        }
    }

    completeCurrent();
}

bool PluginLifecycleSupervisor::transition(
    PluginLifecycleRole role,
    PluginLifecycleState nextState,
    PluginLifecyclePhase phase,
    const QString& diagnostic,
    QString* error)
{
    if (!m_active)
    {
        if (error)
        {
            *error = QStringLiteral(
                "No active lifecycle transaction.");
        }
        return false;
    }

    PluginLifecycleState& state =
        role == PluginLifecycleRole::Active
            ? m_active->activeState
            : m_active->stagedState;
    const PluginLifecycleTransitionDecision decision =
        transitionDecision(state, nextState);
    if (!decision.allowed)
    {
        if (error)
        {
            *error = decision.error;
        }
        return false;
    }
    if (!decision.changed)
    {
        return true;
    }

    PluginLifecycleTransition transitionRecord;
    transitionRecord.transactionId = currentTransactionId();
    transitionRecord.pluginId = currentPluginId();
    transitionRecord.generation =
        role == PluginLifecycleRole::Active
            ? activeGeneration()
            : stagedGeneration();
    transitionRecord.role = role;
    transitionRecord.phase = phase;
    transitionRecord.previousState = state;
    transitionRecord.nextState = nextState;
    transitionRecord.diagnostic = diagnostic;

    state = nextState;
    m_active->phase = phase;
    QPointer<PluginLifecycleSupervisor> self(this);
    emit transitionRecorded(transitionRecord);
    return !self.isNull();
}

bool PluginLifecycleSupervisor::invokeAction(
    const PluginLifecycleAction& action,
    const QString& actionName,
    QString* error)
{
    QString actionError;
    try
    {
        if (action && action(&actionError))
        {
            return true;
        }
    }
    catch (const std::exception& exception)
    {
        actionError = QStringLiteral("%1 threw: %2")
                          .arg(actionName,
                               QString::fromUtf8(exception.what()));
    }
    catch (...)
    {
        actionError = QStringLiteral("%1 threw an unknown exception.")
                          .arg(actionName);
    }

    if (error)
    {
        *error = actionError.isEmpty()
            ? QStringLiteral("Manager action failed: %1.").arg(actionName)
            : actionError;
    }
    return false;
}

bool PluginLifecycleSupervisor::callCanHotReload(
    bool* hotReloadable,
    QString* error)
{
    return invokeParticipantMethod(
        m_active->operation.upgrade.participantObject,
        thread(),
        QStringLiteral("canHotReload"),
        [hotReloadable](IPluginLifecycleParticipant* participant) {
            *hotReloadable = participant->canHotReload();
        },
        error);
}

bool PluginLifecycleSupervisor::callBeginQuiesce(
    const QDeadlineTimer& deadline,
    bool* accepted,
    QString* error)
{
    return invokeParticipantMethod(
        m_active->operation.upgrade.participantObject,
        thread(),
        QStringLiteral("beginQuiesce"),
        [&deadline, accepted](IPluginLifecycleParticipant* participant) {
            *accepted = participant->beginQuiesce(deadline);
        },
        error);
}

bool PluginLifecycleSupervisor::callPendingOperationCount(
    int* pending,
    QString* error)
{
    return invokeParticipantMethod(
        m_active->operation.upgrade.participantObject,
        thread(),
        QStringLiteral("pendingOperationCount"),
        [pending](IPluginLifecycleParticipant* participant) {
            *pending = participant->pendingOperationCount();
        },
        error);
}

bool PluginLifecycleSupervisor::callCancelPendingOperations(
    QString* error)
{
    return invokeParticipantMethod(
        m_active->operation.upgrade.participantObject,
        thread(),
        QStringLiteral("cancelPendingOperations"),
        [](IPluginLifecycleParticipant* participant) {
            participant->cancelPendingOperations();
        },
        error);
}

bool PluginLifecycleSupervisor::callResumeAfterRollback(
    bool* resumed,
    QString* error)
{
    return invokeParticipantMethod(
        m_active->operation.upgrade.participantObject,
        thread(),
        QStringLiteral("resumeAfterRollback"),
        [resumed](IPluginLifecycleParticipant* participant) {
            *resumed = participant->resumeAfterRollback();
        },
        error);
}

bool PluginLifecycleSupervisor::isOnOwnerThread() const
{
    return QThread::currentThread() == thread();
}

bool PluginLifecycleSupervisor::hasOperationForPlugin(
    const QString& pluginId) const
{
    const QString normalizedId = pluginId.trimmed();
    auto operationPluginId = [](const PendingOperation& operation) {
        return operation.kind == OperationKind::Upgrade
            ? operation.upgrade.pluginId.trimmed()
            : operation.coldUnload.pluginId.trimmed();
    };
    if (m_active
        && operationPluginId(m_active->operation) == normalizedId)
    {
        return true;
    }
    for (const PendingOperation& operation : m_operations)
    {
        if (operationPluginId(operation) == normalizedId)
        {
            return true;
        }
    }
    return false;
}

bool PluginLifecycleSupervisor::tokenIsActive(quint64 token) const
{
    return m_active && m_active->token == token;
}

void PluginLifecycleSupervisor::queueStep(
    quint64 token,
    std::function<void(quint64)> step)
{
    QMetaObject::invokeMethod(
        this,
        [this, token, step = std::move(step)] {
            if (tokenIsActive(token))
            {
                step(token);
            }
        },
        Qt::QueuedConnection);
}

void PluginLifecycleSupervisor::failBeforeQuiesce(
    const QString& error,
    PluginLifecyclePhase failurePhase)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    QString transitionError;
    if (!transition(PluginLifecycleRole::Candidate,
                    PluginLifecycleState::RollingBack,
                    PluginLifecyclePhase::RollingBack,
                    error, &transitionError)
        || self.isNull())
    {
        return;
    }

    QString rollbackError;
    const bool rolledBack = invokeAction(
        m_active->operation.upgrade.callbacks.rollbackCandidate,
        QStringLiteral("rollback candidate"), &rollbackError);
    if (self.isNull())
    {
        return;
    }
    if (!transition(PluginLifecycleRole::Candidate,
                    rolledBack ? PluginLifecycleState::Discovered
                               : PluginLifecycleState::Failed,
                    PluginLifecyclePhase::RollingBack,
                    rolledBack ? QString() : rollbackError,
                    &transitionError)
        || self.isNull())
    {
        return;
    }

    PluginLifecycleCompletion completion = completionSnapshot();
    completion.phase = failurePhase;
    completion.error = error;
    completion.rollbackResult = rolledBack
        ? PluginRollbackResult::Succeeded
        : PluginRollbackResult::Failed;
    if (!rolledBack)
    {
        completion.cleanupResponsibilities.append(
            {PluginLifecycleRole::Candidate,
             stagedGeneration(),
             PluginColdCleanupMode::UnloadOnly});
        completion.error += QStringLiteral(" Candidate cleanup failed: %1.")
                                .arg(rollbackError);
    }
    finish(completion);
}

void PluginLifecycleSupervisor::failBeforeCommit(
    const QString& error,
    PluginLifecyclePhase failurePhase)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    QString transitionError;
    if (!transition(PluginLifecycleRole::Candidate,
                    PluginLifecycleState::RollingBack,
                    PluginLifecyclePhase::RollingBack,
                    error, &transitionError)
        || self.isNull())
    {
        return;
    }
    if (!transition(PluginLifecycleRole::Active,
                    PluginLifecycleState::RollingBack,
                    PluginLifecyclePhase::RollingBack,
                    error, &transitionError)
        || self.isNull())
    {
        return;
    }

    QString rollbackError;
    const bool candidateRolledBack = invokeAction(
        m_active->operation.upgrade.callbacks.rollbackCandidate,
        QStringLiteral("rollback candidate"), &rollbackError);
    if (self.isNull())
    {
        return;
    }

    bool activeResumed = false;
    QString resumeError;
    const bool resumeCallSucceeded =
        callResumeAfterRollback(&activeResumed, &resumeError);
    const bool resumeSucceeded =
        resumeCallSucceeded && activeResumed;

    if (!transition(PluginLifecycleRole::Candidate,
                    candidateRolledBack
                        ? PluginLifecycleState::Discovered
                        : PluginLifecycleState::Failed,
                    PluginLifecyclePhase::RollingBack,
                    candidateRolledBack ? QString() : rollbackError,
                    &transitionError)
        || self.isNull())
    {
        return;
    }
    if (!transition(PluginLifecycleRole::Active,
                    resumeSucceeded
                        ? PluginLifecycleState::Started
                        : PluginLifecycleState::Failed,
                    PluginLifecyclePhase::RollingBack,
                    resumeSucceeded ? QString() : resumeError,
                    &transitionError)
        || self.isNull())
    {
        return;
    }

    PluginLifecycleCompletion completion = completionSnapshot();
    completion.phase = failurePhase;
    completion.error = error;
    completion.rollbackResult =
        candidateRolledBack && resumeSucceeded
            ? PluginRollbackResult::Succeeded
            : PluginRollbackResult::Failed;
    if (!candidateRolledBack)
    {
        completion.cleanupResponsibilities.append(
            {PluginLifecycleRole::Candidate,
             stagedGeneration(),
             PluginColdCleanupMode::UnloadOnly});
        completion.error += QStringLiteral(" Candidate rollback failed: %1.")
                                .arg(rollbackError);
    }
    if (!resumeSucceeded)
    {
        completion.cleanupResponsibilities.append(
            {PluginLifecycleRole::Active,
             activeGeneration(),
             PluginColdCleanupMode::StopThenUnload});
        completion.error += QStringLiteral(" Active resume failed: %1.")
                                .arg(resumeError.isEmpty()
                                         ? QStringLiteral(
                                               "resumeAfterRollback returned false")
                                         : resumeError);
    }
    finish(completion);
}

void PluginLifecycleSupervisor::failCommittedCleanup(
    const QString& error,
    PluginLifecyclePhase failurePhase)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    QString transitionError;
    if (!transition(PluginLifecycleRole::Active,
                    PluginLifecycleState::Failed,
                    failurePhase,
                    error, &transitionError)
        || self.isNull())
    {
        return;
    }

    PluginLifecycleCompletion completion = completionSnapshot();
    completion.phase = failurePhase;
    completion.error = error;
    completion.rollbackResult = PluginRollbackResult::NotRequired;
    completion.cleanupResponsibilities.append(
        {PluginLifecycleRole::Active,
         activeGeneration(),
         failurePhase == PluginLifecyclePhase::Unloading
             ? PluginColdCleanupMode::UnloadOnly
             : PluginColdCleanupMode::StopThenUnload});
    finish(completion);
}

void PluginLifecycleSupervisor::failColdUnload(
    const QString& error,
    PluginLifecyclePhase failurePhase)
{
    QPointer<PluginLifecycleSupervisor> self(this);
    QString transitionError;
    if (!transition(PluginLifecycleRole::Active,
                    PluginLifecycleState::Failed,
                    failurePhase,
                    error, &transitionError)
        || self.isNull())
    {
        return;
    }

    PluginLifecycleCompletion completion = completionSnapshot();
    completion.phase = failurePhase;
    completion.error = error;
    completion.cleanupResponsibilities.append(
        {PluginLifecycleRole::Active,
         activeGeneration(),
         failurePhase == PluginLifecyclePhase::Unloading
             ? PluginColdCleanupMode::UnloadOnly
             : PluginColdCleanupMode::StopThenUnload});
    finish(completion);
}

void PluginLifecycleSupervisor::rejectCurrent(const QString& error)
{
    PluginLifecycleCompletion completion = completionSnapshot();
    completion.phase = PluginLifecyclePhase::Validation;
    completion.error = error;
    finish(completion);
}

void PluginLifecycleSupervisor::completeCurrent()
{
    PluginLifecycleCompletion completion = completionSnapshot();
    completion.phase = PluginLifecyclePhase::Complete;
    completion.success = true;
    finish(completion);
}

PluginLifecycleCompletion
PluginLifecycleSupervisor::completionSnapshot() const
{
    PluginLifecycleCompletion completion;
    if (!m_active)
    {
        completion.error = QStringLiteral(
            "No active lifecycle transaction.");
        return completion;
    }

    completion.transactionId = currentTransactionId();
    completion.pluginId = currentPluginId();
    completion.activeGeneration = activeGeneration();
    completion.stagedGeneration = stagedGeneration();
    completion.activeFinalState = m_active->activeState;
    completion.stagedFinalState = m_active->stagedState;
    completion.phase = m_active->phase;
    completion.candidateCommitted = m_active->candidateCommitted;
    return completion;
}

void PluginLifecycleSupervisor::finish(
    const PluginLifecycleCompletion& completion)
{
    const PendingOperation operation = m_active->operation;
    if (completion.success
        && (completion.activeFinalState ==
                PluginLifecycleState::Discovered
            || completion.activeFinalState ==
                PluginLifecycleState::Disabled))
    {
        m_finalColdStates.insert(
            coldOperationKey(completion.pluginId,
                             completion.activeGeneration),
            completion.activeFinalState);
    }

    m_active.reset();
    QPointer<PluginLifecycleSupervisor> self(this);
    emit transactionCompleted(completion);
    if (self.isNull())
    {
        return;
    }
    for (const quint64 transactionId : operation.mergedTransactionIds)
    {
        PluginLifecycleCompletion mergedCompletion = completion;
        mergedCompletion.transactionId = transactionId;
        emit transactionCompleted(mergedCompletion);
        if (self.isNull())
        {
            return;
        }
    }
    scheduleNext();
}

QString PluginLifecycleSupervisor::coldOperationKey(
    const QString& pluginId,
    quint64 generation)
{
    return pluginId.trimmed() + QChar(0x1f)
        + QString::number(generation);
}

PluginLifecycleSupervisor::ColdMergeResult
PluginLifecycleSupervisor::mergeColdUnloadRequest(
    const PluginColdUnloadRequest& request)
{
    const QString normalizedId = request.pluginId.trimmed();
    auto mergeInto = [&request](PendingOperation* operation) {
        const PluginColdUnloadRequest& existing = operation->coldUnload;
        if (existing.sourceState != request.sourceState
            || existing.cleanupMode != request.cleanupMode
            || existing.callbackSetId != request.callbackSetId)
        {
            return ColdMergeResult::Conflict;
        }
        const quint64 primaryId =
            operation->coldUnload.transactionId;
        if (request.transactionId != primaryId
            && !operation->mergedTransactionIds.contains(
                request.transactionId))
        {
            operation->mergedTransactionIds.append(
                request.transactionId);
        }
        operation->coldUnload.disableAfterUnload =
            operation->coldUnload.disableAfterUnload
            || request.disableAfterUnload;
        return ColdMergeResult::Merged;
    };

    auto inspectOperation = [&](PendingOperation* operation) {
        const QString existingId =
            operation->kind == OperationKind::Upgrade
                ? operation->upgrade.pluginId.trimmed()
                : operation->coldUnload.pluginId.trimmed();
        if (existingId != normalizedId)
        {
            return ColdMergeResult::NoMatch;
        }
        if (operation->kind != OperationKind::ColdUnload
            || operation->coldUnload.generation != request.generation)
        {
            return ColdMergeResult::Conflict;
        }
        return mergeInto(operation);
    };

    if (m_active)
    {
        const ColdMergeResult result = inspectOperation(&m_active->operation);
        if (result != ColdMergeResult::NoMatch)
        {
            return result;
        }
    }

    for (PendingOperation& operation : m_operations)
    {
        const ColdMergeResult result = inspectOperation(&operation);
        if (result != ColdMergeResult::NoMatch)
        {
            return result;
        }
    }
    return ColdMergeResult::NoMatch;
}

quint64 PluginLifecycleSupervisor::currentTransactionId() const
{
    return m_active->operation.kind == OperationKind::Upgrade
        ? m_active->operation.upgrade.transactionId
        : m_active->operation.coldUnload.transactionId;
}

QString PluginLifecycleSupervisor::currentPluginId() const
{
    return m_active->operation.kind == OperationKind::Upgrade
        ? m_active->operation.upgrade.pluginId
        : m_active->operation.coldUnload.pluginId;
}

quint64 PluginLifecycleSupervisor::activeGeneration() const
{
    return m_active->operation.kind == OperationKind::Upgrade
        ? m_active->operation.upgrade.activeGeneration
        : m_active->operation.coldUnload.generation;
}

quint64 PluginLifecycleSupervisor::stagedGeneration() const
{
    return m_active->operation.kind == OperationKind::Upgrade
        ? m_active->operation.upgrade.stagedGeneration
        : 0;
}
