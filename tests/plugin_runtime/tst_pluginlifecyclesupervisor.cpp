#include "fakepluginlifecycle.h"

#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <QTimer>

class PluginLifecycleSupervisorTest final : public QObject
{
    Q_OBJECT

private slots:
    void transitionValidationIsRuntimeSafeAndIdempotent();
    void successfulUpgradeRecordsRolesGenerationsAndOrder();
    void deadlineIsIndependentlyQueryable();
    void delayedDrainCompletesWithoutCancellation();
    void deadlineCancelsExactlyOnceThenContinues();
    void graceExpiryRollsBackWithoutStopOrUnload();
    void stageFailureCleansCandidateWithoutResumingActive();
    void startFailureRollsBackAndResumesActive();
    void commitFailureRollsBackAndResumesActive();
    void beginQuiesceFalseRollsBackAndResumesActive();
    void participantExceptionsAreContained_data();
    void participantExceptionsAreContained();
    void resumeExceptionFinishesActiveFailed();
    void rollbackFailureLeavesCandidateFailed();
    void stopFailureAfterCommitKeepsCandidateStarted();
    void unloadFailureAfterCommitKeepsCandidateStarted();
    void illegalUpgradeSourceRejectsWithoutCallbacks();
    void legacyPluginCannotHotReload();
    void participantCanRejectHotReload();
    void crossTypeOperationsForPluginConflict();
    void externalColdAfterUpgradeUsesFinalGenerationState();
    void nonInterfaceParticipantIsRejected();
    void participantSelfDestructionFailsSafely();
    void wrongThreadParticipantIsRejected();
    void queuedParticipantDestructionFailsWithoutCallbacks();
    void duplicateUpgradeForPluginIsRejected();
    void staleActiveGenerationRejectsBeforeParticipantCall();
    void managerCallbackCanDestroySupervisor_data();
    void managerCallbackCanDestroySupervisor();
    void doubleRollbackAndResumeFailureReportsBothCleanups();
    void coldUnloadStartedStopsThenUnloads();
    void coldUnloadStoppedUnloadsOnly();
    void coldUnloadLoadedOrInitializedUnloadsOnly_data();
    void coldUnloadLoadedOrInitializedUnloadsOnly();
    void coldUnloadRequiresNoLiveWorkProof();
    void coldUnloadRejectsWhenLiveWorkRemains();
    void coldStopFailureCanRetryStopThenUnload();
    void coldUnloadFailureCanRetryUnloadOnly();
    void coldUnloadCanDisableGeneration();
    void duplicateColdUnloadMergesCallbacks();
    void duplicateActiveColdUnloadMergesCallbacks();
    void disableAfterUnloadCanFollowDiscoveredGeneration();
    void disableMergeDuringFinalTransitionUpdatesTarget();
    void conflictingColdUnloadDoesNotMerge_data();
    void conflictingColdUnloadDoesNotMerge();
    void repeatedColdUnloadAfterFinalStateIsNoOp();
    void coldUnloadFinalStateIsNoOp_data();
    void coldUnloadFinalStateIsNoOp();
    void coldUnloadIllegalSourceRejectsWithoutCallbacks();
    void publicRequestsEnforceThreadAffinity();
    void synchronousDestructionDuringTransitionIsSafe();
    void synchronousDestructionDuringCompletionIsSafe();
    void destroyingSupervisorWhileTimerActiveIsSafe();
    void forgetGenerationEvictsFinalColdState();
    void managerCallbackExceptionsAreContained_data();
    void managerCallbackExceptionsAreContained();
    void failureTransitionCarriesTransactionIdentityAndDiagnostic();
    void queuedTransactionsRemainTokenIsolated();
};

namespace
{
PluginLifecycleCompletion completionFrom(const QSignalSpy& spy, int index = 0)
{
    return qvariant_cast<PluginLifecycleCompletion>(
        spy.at(index).first());
}

PluginLifecycleTransition transitionFrom(const QSignalSpy& spy, int index)
{
    return qvariant_cast<PluginLifecycleTransition>(
        spy.at(index).first());
}

PluginLifecyclePolicy fastPolicy()
{
    PluginLifecyclePolicy policy;
    policy.quiesceTimeoutMs = 250;
    policy.cancellationGraceMs = 300;
    policy.pollIntervalMs = 10;
    return policy;
}

void compareTransition(const PluginLifecycleTransition& transition,
                       PluginLifecycleRole role,
                       quint64 generation,
                       PluginLifecycleState from,
                       PluginLifecycleState to,
                       PluginLifecyclePhase phase)
{
    QCOMPARE(transition.transactionId, quint64(41));
    QCOMPARE(transition.pluginId, QStringLiteral("test.plugin"));
    QCOMPARE(transition.role, role);
    QCOMPARE(transition.generation, generation);
    QCOMPARE(transition.previousState, from);
    QCOMPARE(transition.nextState, to);
    QCOMPARE(transition.phase, phase);
}

struct ColdHarness
{
    PluginColdUnloadRequest request(PluginLifecycleState source,
                                    bool includeStop = true)
    {
        PluginColdUnloadRequest result;
        result.transactionId = transactionId;
        result.pluginId = pluginId;
        result.generation = generation;
        result.callbackSetId = callbackSetId;
        result.sourceState = source;
        result.cleanupMode = cleanupMode;
        result.disableAfterUnload = disableAfterUnload;
        if (includeProof)
        {
            result.noLiveWork = [this](QString* error) {
                ++proofCalls;
                if (!proofSucceeds && error)
                {
                    *error = QStringLiteral("live work remains");
                }
                return proofSucceeds;
            };
        }
        if (includeStop)
        {
            result.stopActive = [this](QString* error) {
                ++stopCalls;
                if (!stopSucceeds && error)
                {
                    *error = QStringLiteral("cold stop failed");
                }
                return stopSucceeds;
            };
        }
        result.unloadActive = [this](QString* error) {
            ++unloadCalls;
            if (!unloadSucceeds && error)
            {
                *error = QStringLiteral("cold unload failed");
            }
            return unloadSucceeds;
        };
        return result;
    }

    quint64 transactionId = 201;
    QString pluginId = QStringLiteral("legacy.plugin");
    quint64 generation = 3;
    quint64 callbackSetId = 77;
    PluginColdCleanupMode cleanupMode =
        PluginColdCleanupMode::InferFromState;
    bool disableAfterUnload = false;
    bool includeProof = true;
    bool proofSucceeds = true;
    bool stopSucceeds = true;
    bool unloadSucceeds = true;
    int proofCalls = 0;
    int stopCalls = 0;
    int unloadCalls = 0;
};
}

void PluginLifecycleSupervisorTest::
    transitionValidationIsRuntimeSafeAndIdempotent()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle participant;
    QSignalSpy transitions(&supervisor,
                           &PluginLifecycleSupervisor::transitionRecorded);
    const PluginLifecycleTransitionDecision same =
        PluginLifecycleSupervisor::transitionDecision(
            PluginLifecycleState::Started,
            PluginLifecycleState::Started);
    QVERIFY(same.allowed);
    QVERIFY(!same.changed);
    QVERIFY(same.error.isEmpty());
    QCOMPARE(transitions.count(), 0);
    QCOMPARE(participant.canHotReloadCalls, 0);
    QCOMPARE(participant.beginQuiesceCalls, 0);

    const PluginLifecycleTransitionDecision illegal =
        PluginLifecycleSupervisor::transitionDecision(
            PluginLifecycleState::Loaded,
            PluginLifecycleState::Started);
    QVERIFY(!illegal.allowed);
    QVERIFY(!illegal.changed);
    QVERIFY(illegal.error.contains(QStringLiteral("illegal"),
                                   Qt::CaseInsensitive));

    QVERIFY(PluginLifecycleSupervisor::isTransitionAllowed(
        PluginLifecycleState::Failed,
        PluginLifecycleState::Stopping));
    QVERIFY(PluginLifecycleSupervisor::isTransitionAllowed(
        PluginLifecycleState::Failed,
        PluginLifecycleState::Unloading));
}

void PluginLifecycleSupervisorTest::
    successfulUpgradeRecordsRolesGenerationsAndOrder()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    QStringList callbackOrder;
    participant.sharedCallbackOrder = &callbackOrder;
    actions.sharedCallbackOrder = &callbackOrder;
    QSignalSpy transitions(&supervisor,
                           &PluginLifecycleSupervisor::transitionRecorded);
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QCOMPARE(completed.count(), 0);
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(result.success);
    QCOMPARE(result.transactionId, quint64(41));
    QCOMPARE(result.pluginId, QStringLiteral("test.plugin"));
    QCOMPARE(result.activeGeneration, quint64(7));
    QCOMPARE(result.stagedGeneration, quint64(8));
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Started);
    QVERIFY(result.candidateCommitted);
    QCOMPARE(result.phase, PluginLifecyclePhase::Complete);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::NotRequired);
    QCOMPARE(actions.callOrder,
             QStringList({QStringLiteral("validate"),
                          QStringLiteral("stage"),
                          QStringLiteral("start"),
                          QStringLiteral("commit"),
                          QStringLiteral("stop"),
                          QStringLiteral("unload")}));
    QCOMPARE(callbackOrder,
             QStringList({QStringLiteral("validate"),
                          QStringLiteral("stage"),
                          QStringLiteral("beginQuiesce"),
                          QStringLiteral("start"),
                          QStringLiteral("commit"),
                          QStringLiteral("stop"),
                          QStringLiteral("unload")}));

    QCOMPARE(transitions.count(), 9);
    compareTransition(transitionFrom(transitions, 0),
                      PluginLifecycleRole::Candidate, 8,
                      PluginLifecycleState::Discovered,
                      PluginLifecycleState::Staging,
                      PluginLifecyclePhase::Staging);
    compareTransition(transitionFrom(transitions, 1),
                      PluginLifecycleRole::Candidate, 8,
                      PluginLifecycleState::Staging,
                      PluginLifecycleState::Initialized,
                      PluginLifecyclePhase::Staging);
    compareTransition(transitionFrom(transitions, 2),
                      PluginLifecycleRole::Active, 7,
                      PluginLifecycleState::Started,
                      PluginLifecycleState::Quiescing,
                      PluginLifecyclePhase::Quiescing);
    compareTransition(transitionFrom(transitions, 3),
                      PluginLifecycleRole::Candidate, 8,
                      PluginLifecycleState::Initialized,
                      PluginLifecycleState::Starting,
                      PluginLifecyclePhase::Starting);
    compareTransition(transitionFrom(transitions, 4),
                      PluginLifecycleRole::Candidate, 8,
                      PluginLifecycleState::Starting,
                      PluginLifecycleState::Started,
                      PluginLifecyclePhase::Committing);
    compareTransition(transitionFrom(transitions, 5),
                      PluginLifecycleRole::Active, 7,
                      PluginLifecycleState::Quiescing,
                      PluginLifecycleState::Stopping,
                      PluginLifecyclePhase::Stopping);
    compareTransition(transitionFrom(transitions, 6),
                      PluginLifecycleRole::Active, 7,
                      PluginLifecycleState::Stopping,
                      PluginLifecycleState::Stopped,
                      PluginLifecyclePhase::Stopping);
    compareTransition(transitionFrom(transitions, 7),
                      PluginLifecycleRole::Active, 7,
                      PluginLifecycleState::Stopped,
                      PluginLifecycleState::Unloading,
                      PluginLifecyclePhase::Unloading);
    compareTransition(transitionFrom(transitions, 8),
                      PluginLifecycleRole::Active, 7,
                      PluginLifecycleState::Unloading,
                      PluginLifecycleState::Discovered,
                      PluginLifecyclePhase::Unloading);
}

void PluginLifecycleSupervisorTest::deadlineIsIndependentlyQueryable()
{
    PluginLifecyclePolicy policy = fastPolicy();
    policy.quiesceTimeoutMs = 200;
    PluginLifecycleSupervisor supervisor(policy);
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    QVERIFY(!participant.receivedDeadline.isForever());
    QVERIFY(participant.deadlineRemainingAtBegin > 0);
    QVERIFY(participant.deadlineRemainingAtBegin <=
            policy.quiesceTimeoutMs);
}

void PluginLifecycleSupervisorTest::
    delayedDrainCompletesWithoutCancellation()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    participant.pendingOperations = 1;
    FakeLifecycleActions actions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    participant.pendingOperationObserved = [&participant] {
        participant.pendingOperationObserved = {};
        QMetaObject::invokeMethod(
            &participant,
            [&participant] { participant.pendingOperations = 0; },
            Qt::QueuedConnection);
    };

    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, 2000);
    QVERIFY(completionFrom(completed).success);
    QCOMPARE(participant.cancelCalls, 0);
    QVERIFY(participant.pendingCountCalls > 1);
}

void PluginLifecycleSupervisorTest::
    deadlineCancelsExactlyOnceThenContinues()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    participant.pendingOperations = 1;
    participant.cancelDrainsOperations = true;
    FakeLifecycleActions actions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, 2000);

    QVERIFY(completionFrom(completed).success);
    QCOMPARE(participant.cancelCalls, 1);
}

void PluginLifecycleSupervisorTest::
    graceExpiryRollsBackWithoutStopOrUnload()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    participant.pendingOperations = 1;
    FakeLifecycleActions actions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, 2500);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Quiescing);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Started);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::Succeeded);
    QVERIFY(!result.candidateCommitted);
    QCOMPARE(participant.cancelCalls, 1);
    QCOMPARE(participant.resumeCalls, 1);
    QCOMPARE(actions.rollbackCalls, 1);
    QCOMPARE(actions.stopCalls, 0);
    QCOMPARE(actions.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    stageFailureCleansCandidateWithoutResumingActive()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    actions.stageSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Staging);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Started);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::Succeeded);
    QCOMPARE(actions.rollbackCalls, 1);
    QCOMPARE(participant.beginQuiesceCalls, 0);
    QCOMPARE(participant.resumeCalls, 0);
    QCOMPARE(actions.stopCalls, 0);
    QCOMPARE(actions.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    startFailureRollsBackAndResumesActive()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    actions.startSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Starting);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Started);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::Succeeded);
    QCOMPARE(actions.rollbackCalls, 1);
    QCOMPARE(participant.resumeCalls, 1);
    QCOMPARE(actions.stopCalls, 0);
}

void PluginLifecycleSupervisorTest::
    commitFailureRollsBackAndResumesActive()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    actions.commitSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Committing);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Started);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::Succeeded);
    QCOMPARE(actions.rollbackCalls, 1);
    QCOMPARE(participant.resumeCalls, 1);
    QCOMPARE(actions.stopCalls, 0);
    QCOMPARE(actions.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    beginQuiesceFalseRollsBackAndResumesActive()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    participant.beginQuiesceSucceeds = false;
    FakeLifecycleActions actions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Quiescing);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Started);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(actions.rollbackCalls, 1);
    QCOMPARE(participant.resumeCalls, 1);
}

void PluginLifecycleSupervisorTest::
    participantExceptionsAreContained_data()
{
    QTest::addColumn<QString>("method");

    QTest::newRow("can-hot-reload")
        << QStringLiteral("canHotReload");
    QTest::newRow("begin-quiesce")
        << QStringLiteral("beginQuiesce");
    QTest::newRow("pending-count")
        << QStringLiteral("pendingOperationCount");
    QTest::newRow("cancel")
        << QStringLiteral("cancelPendingOperations");
}

void PluginLifecycleSupervisorTest::participantExceptionsAreContained()
{
    QFETCH(QString, method);

    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    if (method == QStringLiteral("canHotReload"))
    {
        participant.throwCanHotReload = true;
    }
    else if (method == QStringLiteral("beginQuiesce"))
    {
        participant.throwBeginQuiesce = true;
    }
    else if (method == QStringLiteral("pendingOperationCount"))
    {
        participant.throwPendingOperationCount = true;
    }
    else
    {
        participant.pendingOperations = 1;
        participant.throwCancelPendingOperations = true;
    }
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, 2500);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QVERIFY2(result.error.contains(method), qPrintable(result.error));
    QCOMPARE(actions.stopCalls, 0);
    QCOMPARE(actions.unloadCalls, 0);
    if (method == QStringLiteral("canHotReload"))
    {
        QCOMPARE(actions.stageCalls, 0);
        QCOMPARE(actions.rollbackCalls, 0);
        QCOMPARE(participant.resumeCalls, 0);
        QCOMPARE(result.phase, PluginLifecyclePhase::Validation);
    }
    else
    {
        QCOMPARE(actions.stageCalls, 1);
        QCOMPARE(actions.rollbackCalls, 1);
        QCOMPARE(participant.resumeCalls, 1);
        QCOMPARE(result.activeFinalState, PluginLifecycleState::Started);
    }
}

void PluginLifecycleSupervisorTest::
    resumeExceptionFinishesActiveFailed()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    participant.throwResumeAfterRollback = true;
    FakeLifecycleActions actions;
    actions.startSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Failed);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::Failed);
    QVERIFY(result.error.contains(
        QStringLiteral("resumeAfterRollback")));
}

void PluginLifecycleSupervisorTest::
    rollbackFailureLeavesCandidateFailed()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    actions.startSucceeds = false;
    actions.rollbackSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Started);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Failed);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::Failed);
    QCOMPARE(result.cleanupResponsibilities.size(), 1);
    QCOMPARE(result.cleanupResponsibilities.first().role,
             PluginLifecycleRole::Candidate);
    QCOMPARE(result.cleanupResponsibilities.first().generation, quint64(8));
    QCOMPARE(result.cleanupResponsibilities.first().mode,
             PluginColdCleanupMode::UnloadOnly);
    QCOMPARE(participant.resumeCalls, 1);
    QVERIFY(result.error.contains(QStringLiteral("rollback failed")));
}

void PluginLifecycleSupervisorTest::
    stopFailureAfterCommitKeepsCandidateStarted()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    actions.stopSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Stopping);
    QVERIFY(result.candidateCommitted);
    QCOMPARE(result.cleanupResponsibilities.size(), 1);
    QCOMPARE(result.cleanupResponsibilities.first().role,
             PluginLifecycleRole::Active);
    QCOMPARE(result.cleanupResponsibilities.first().generation, quint64(7));
    QCOMPARE(result.cleanupResponsibilities.first().mode,
             PluginColdCleanupMode::StopThenUnload);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Failed);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Started);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::NotRequired);
    QCOMPARE(actions.rollbackCalls, 0);
    QCOMPARE(participant.resumeCalls, 0);
    QCOMPARE(actions.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    unloadFailureAfterCommitKeepsCandidateStarted()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    actions.unloadSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Unloading);
    QVERIFY(result.candidateCommitted);
    QCOMPARE(result.cleanupResponsibilities.size(), 1);
    QCOMPARE(result.cleanupResponsibilities.first().role,
             PluginLifecycleRole::Active);
    QCOMPARE(result.cleanupResponsibilities.first().generation, quint64(7));
    QCOMPARE(result.cleanupResponsibilities.first().mode,
             PluginColdCleanupMode::UnloadOnly);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Failed);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Started);
    QCOMPARE(result.rollbackResult, PluginRollbackResult::NotRequired);
    QCOMPARE(actions.rollbackCalls, 0);
    QCOMPARE(participant.resumeCalls, 0);
    QCOMPARE(actions.stopCalls, 1);
    QCOMPARE(actions.unloadCalls, 1);
}

void PluginLifecycleSupervisorTest::
    illegalUpgradeSourceRejectsWithoutCallbacks()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    PluginUpgradeRequest request =
        testUpgradeRequest(&participant, &actions);
    request.sourceState = PluginLifecycleState::Loaded;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(request));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Validation);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Loaded);
    QCOMPARE(participant.canHotReloadCalls, 0);
    QCOMPARE(actions.stageCalls, 0);
    QCOMPARE(actions.rollbackCalls, 0);
}

void PluginLifecycleSupervisorTest::legacyPluginCannotHotReload()
{
    PluginLifecycleSupervisor supervisor;
    FakeLifecycleActions actions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(nullptr, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QVERIFY(result.error.contains(QStringLiteral("legacy"),
                                  Qt::CaseInsensitive));
    QCOMPARE(actions.stageCalls, 0);
}

void PluginLifecycleSupervisorTest::participantCanRejectHotReload()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle participant;
    participant.hotReloadable = false;
    FakeLifecycleActions actions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    QVERIFY(!completionFrom(completed).success);
    QCOMPARE(participant.canHotReloadCalls, 1);
    QCOMPARE(participant.beginQuiesceCalls, 0);
    QCOMPARE(actions.stageCalls, 0);
}

void PluginLifecycleSupervisorTest::
    crossTypeOperationsForPluginConflict()
{
    {
        PluginLifecycleSupervisor supervisor;
        FakePluginLifecycle participant;
        FakeLifecycleActions actions;
        ColdHarness cold;
        cold.pluginId = QStringLiteral("test.plugin");
        cold.generation = 7;
        QSignalSpy completed(
            &supervisor,
            &PluginLifecycleSupervisor::transactionCompleted);

        QVERIFY(supervisor.requestUpgrade(
            testUpgradeRequest(&participant, &actions, 100)));
        QVERIFY(!supervisor.requestColdUnload(
            cold.request(PluginLifecycleState::Started)));
        QTRY_COMPARE(completed.count(), 1);
        QVERIFY(completionFrom(completed).success);
        QCOMPARE(cold.proofCalls, 0);
    }

    {
        PluginLifecycleSupervisor supervisor;
        ColdHarness cold;
        cold.pluginId = QStringLiteral("test.plugin");
        FakePluginLifecycle participant;
        FakeLifecycleActions actions;
        QSignalSpy completed(
            &supervisor,
            &PluginLifecycleSupervisor::transactionCompleted);

        QVERIFY(supervisor.requestColdUnload(
            cold.request(PluginLifecycleState::Started)));
        QVERIFY(!supervisor.requestUpgrade(
            testUpgradeRequest(&participant, &actions, 100)));
        QTRY_COMPARE(completed.count(), 1);
        QVERIFY(completionFrom(completed).success);
        QCOMPARE(actions.validateCalls, 0);
        QCOMPARE(participant.canHotReloadCalls, 0);
    }
}

void PluginLifecycleSupervisorTest::
    externalColdAfterUpgradeUsesFinalGenerationState()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    ColdHarness cold;
    cold.transactionId = 201;
    cold.pluginId = QStringLiteral("test.plugin");
    cold.generation = 7;
    bool coldAccepted = false;
    connect(&supervisor,
            &PluginLifecycleSupervisor::transactionCompleted,
            &supervisor,
            [&supervisor, &cold, &coldAccepted](
                const PluginLifecycleCompletion& completion) {
                if (completion.transactionId == 100)
                {
                    coldAccepted = supervisor.requestColdUnload(
                        cold.request(PluginLifecycleState::Started));
                }
            });
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions, 100)));
    QTRY_COMPARE(completed.count(), 2);

    QVERIFY(coldAccepted);
    const PluginLifecycleCompletion coldResult = completionFrom(completed, 1);
    QVERIFY(coldResult.success);
    QCOMPARE(coldResult.activeFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(cold.proofCalls, 0);
    QCOMPARE(cold.stopCalls, 0);
    QCOMPARE(cold.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::nonInterfaceParticipantIsRejected()
{
    PluginLifecycleSupervisor supervisor;
    QObject nonParticipant;
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    PluginUpgradeRequest request =
        testUpgradeRequest(&participant, &actions);
    request.participantObject = &nonParticipant;

    QVERIFY(!supervisor.requestUpgrade(request));
    QCOMPARE(actions.validateCalls, 0);
    QCOMPARE(participant.canHotReloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    participantSelfDestructionFailsSafely()
{
    PluginLifecycleSupervisor supervisor;
    auto* participant = new FakePluginLifecycle;
    participant->selfDestroyMethod = QStringLiteral("canHotReload");
    QPointer<FakePluginLifecycle> participantGuard(participant);
    FakeLifecycleActions actions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    QVERIFY(participantGuard.isNull());
    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QVERIFY(result.error.contains(QStringLiteral("destroyed"),
                                  Qt::CaseInsensitive));
    QCOMPARE(actions.stageCalls, 0);
    QCOMPARE(actions.stopCalls, 0);
    QCOMPARE(actions.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::wrongThreadParticipantIsRejected()
{
    PluginLifecycleSupervisor supervisor;
    QThread worker;
    auto* participant = new FakePluginLifecycle;
    participant->moveToThread(&worker);
    worker.start();
    FakeLifecycleActions actions;

    QVERIFY(!supervisor.requestUpgrade(
        testUpgradeRequest(participant, &actions)));
    QCOMPARE(actions.validateCalls, 0);
    QCOMPARE(participant->canHotReloadCalls, 0);

    QThread* ownerThread = QThread::currentThread();
    QVERIFY(QMetaObject::invokeMethod(
        participant,
        [participant, ownerThread] {
            participant->moveToThread(ownerThread);
        },
        Qt::BlockingQueuedConnection));
    worker.quit();
    QVERIFY(worker.wait(2000));
    delete participant;
}

void PluginLifecycleSupervisorTest::
    queuedParticipantDestructionFailsWithoutCallbacks()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle blocker;
    blocker.pendingOperations = 1;
    blocker.cancelDrainsOperations = true;
    FakeLifecycleActions blockerActions;
    auto* queuedParticipant = new FakePluginLifecycle;
    QSignalSpy participantDestroyed(queuedParticipant, &QObject::destroyed);
    FakeLifecycleActions queuedActions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(testUpgradeRequest(
        &blocker, &blockerActions, 100, QStringLiteral("blocker.plugin"))));
    QVERIFY(supervisor.requestUpgrade(testUpgradeRequest(
        queuedParticipant, &queuedActions, 101,
        QStringLiteral("queued.plugin"))));
    delete queuedParticipant;
    QCOMPARE(participantDestroyed.count(), 1);

    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 2, 3000);
    QVERIFY(completionFrom(completed, 0).success);
    const PluginLifecycleCompletion queuedResult =
        completionFrom(completed, 1);
    QVERIFY(!queuedResult.success);
    QVERIFY(queuedResult.error.contains(QStringLiteral("destroyed"),
                                        Qt::CaseInsensitive));
    QCOMPARE(queuedActions.validateCalls, 0);
    QCOMPARE(queuedActions.stageCalls, 0);
    QCOMPARE(queuedActions.stopCalls, 0);
    QCOMPARE(queuedActions.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    duplicateUpgradeForPluginIsRejected()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle firstParticipant;
    FakeLifecycleActions firstActions;
    FakePluginLifecycle conflictingParticipant;
    FakeLifecycleActions conflictingActions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&firstParticipant, &firstActions, 100)));
    QVERIFY(!supervisor.requestUpgrade(
        testUpgradeRequest(&conflictingParticipant,
                           &conflictingActions, 101)));
    QTRY_COMPARE(completed.count(), 1);

    QVERIFY(completionFrom(completed).success);
    QCOMPARE(conflictingActions.validateCalls, 0);
    QCOMPARE(conflictingActions.stageCalls, 0);
    QCOMPARE(conflictingParticipant.canHotReloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    staleActiveGenerationRejectsBeforeParticipantCall()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle firstParticipant;
    FakeLifecycleActions firstActions;
    FakePluginLifecycle staleParticipant;
    FakeLifecycleActions staleActions;
    staleActions.validateSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&firstParticipant, &firstActions, 100)));
    QTRY_COMPARE(completed.count(), 1);
    QVERIFY(completionFrom(completed).success);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&staleParticipant, &staleActions, 101)));
    QTRY_COMPARE(completed.count(), 2);

    const PluginLifecycleCompletion staleResult =
        completionFrom(completed, 1);
    QVERIFY(!staleResult.success);
    QVERIFY(staleResult.error.contains(QStringLiteral("generation"),
                                       Qt::CaseInsensitive));
    QCOMPARE(staleActions.validateCalls, 1);
    QCOMPARE(staleActions.stageCalls, 0);
    QCOMPARE(staleParticipant.canHotReloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    managerCallbackCanDestroySupervisor_data()
{
    QTest::addColumn<QString>("boundary");
    QTest::newRow("validate") << QStringLiteral("validate");
    QTest::newRow("stage") << QStringLiteral("stage");
    QTest::newRow("start") << QStringLiteral("start");
    QTest::newRow("commit") << QStringLiteral("commit");
    QTest::newRow("stop") << QStringLiteral("stop");
    QTest::newRow("unload") << QStringLiteral("unload");
    QTest::newRow("rollback") << QStringLiteral("rollback");
}

void PluginLifecycleSupervisorTest::
    managerCallbackCanDestroySupervisor()
{
    QFETCH(QString, boundary);
    auto* supervisor = new PluginLifecycleSupervisor;
    QPointer<PluginLifecycleSupervisor> supervisorGuard(supervisor);
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    if (boundary == QStringLiteral("rollback"))
    {
        actions.startSucceeds = false;
    }
    PluginUpgradeRequest request =
        testUpgradeRequest(&participant, &actions);
    const PluginLifecycleAction destroySupervisor =
        [supervisor](QString*) {
            delete supervisor;
            return true;
        };

    if (boundary == QStringLiteral("validate"))
    {
        request.validateActiveGeneration = destroySupervisor;
    }
    else if (boundary == QStringLiteral("stage"))
    {
        request.callbacks.stageCandidate = destroySupervisor;
    }
    else if (boundary == QStringLiteral("start"))
    {
        request.callbacks.startCandidate = destroySupervisor;
    }
    else if (boundary == QStringLiteral("commit"))
    {
        request.callbacks.commitCandidate = destroySupervisor;
    }
    else if (boundary == QStringLiteral("stop"))
    {
        request.callbacks.stopActive = destroySupervisor;
    }
    else if (boundary == QStringLiteral("unload"))
    {
        request.callbacks.unloadActive = destroySupervisor;
    }
    else
    {
        request.callbacks.rollbackCandidate = destroySupervisor;
    }

    QVERIFY(supervisor->requestUpgrade(request));
    QTRY_VERIFY(supervisorGuard.isNull());
}

void PluginLifecycleSupervisorTest::
    doubleRollbackAndResumeFailureReportsBothCleanups()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle participant;
    participant.resumeSucceeds = false;
    FakeLifecycleActions actions;
    actions.startSucceeds = false;
    actions.rollbackSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.cleanupResponsibilities.size(), 2);
    QCOMPARE(result.cleanupResponsibilities.at(0).role,
             PluginLifecycleRole::Candidate);
    QCOMPARE(result.cleanupResponsibilities.at(0).generation, quint64(8));
    QCOMPARE(result.cleanupResponsibilities.at(0).mode,
             PluginColdCleanupMode::UnloadOnly);
    QCOMPARE(result.cleanupResponsibilities.at(1).role,
             PluginLifecycleRole::Active);
    QCOMPARE(result.cleanupResponsibilities.at(1).generation, quint64(7));
    QCOMPARE(result.cleanupResponsibilities.at(1).mode,
             PluginColdCleanupMode::StopThenUnload);
}

void PluginLifecycleSupervisorTest::
    coldUnloadStartedStopsThenUnloads()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(result.success);
    QCOMPARE(result.activeGeneration, quint64(3));
    QCOMPARE(result.stagedGeneration, quint64(0));
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(result.stagedFinalState, PluginLifecycleState::Discovered);
    QVERIFY(!result.candidateCommitted);
    QCOMPARE(harness.proofCalls, 1);
    QCOMPARE(harness.stopCalls, 1);
    QCOMPARE(harness.unloadCalls, 1);
}

void PluginLifecycleSupervisorTest::
    coldUnloadStoppedUnloadsOnly()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Stopped, false)));
    QTRY_COMPARE(completed.count(), 1);

    QVERIFY(completionFrom(completed).success);
    QCOMPARE(harness.proofCalls, 1);
    QCOMPARE(harness.stopCalls, 0);
    QCOMPARE(harness.unloadCalls, 1);
}

void PluginLifecycleSupervisorTest::
    coldUnloadLoadedOrInitializedUnloadsOnly_data()
{
    QTest::addColumn<int>("sourceState");
    QTest::newRow("loaded")
        << static_cast<int>(PluginLifecycleState::Loaded);
    QTest::newRow("initialized")
        << static_cast<int>(PluginLifecycleState::Initialized);
}

void PluginLifecycleSupervisorTest::
    coldUnloadLoadedOrInitializedUnloadsOnly()
{
    QFETCH(int, sourceState);
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(static_cast<PluginLifecycleState>(sourceState),
                        false)));
    QTRY_COMPARE(completed.count(), 1);

    QVERIFY(completionFrom(completed).success);
    QCOMPARE(harness.proofCalls, 1);
    QCOMPARE(harness.stopCalls, 0);
    QCOMPARE(harness.unloadCalls, 1);
}

void PluginLifecycleSupervisorTest::
    coldStopFailureCanRetryStopThenUnload()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    harness.stopSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion failed = completionFrom(completed);
    QVERIFY(!failed.success);
    QCOMPARE(failed.cleanupResponsibilities.size(), 1);
    QCOMPARE(failed.cleanupResponsibilities.first().role,
             PluginLifecycleRole::Active);
    QCOMPARE(failed.cleanupResponsibilities.first().generation, quint64(3));
    QCOMPARE(failed.cleanupResponsibilities.first().mode,
             PluginColdCleanupMode::StopThenUnload);
    QCOMPARE(failed.activeFinalState, PluginLifecycleState::Failed);
    QCOMPARE(harness.stopCalls, 1);
    QCOMPARE(harness.unloadCalls, 0);

    harness.transactionId = 202;
    harness.cleanupMode = failed.cleanupResponsibilities.first().mode;
    harness.stopSucceeds = true;
    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Failed)));
    QTRY_COMPARE(completed.count(), 2);

    const PluginLifecycleCompletion retried = completionFrom(completed, 1);
    QVERIFY(retried.success);
    QCOMPARE(retried.activeFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(harness.proofCalls, 2);
    QCOMPARE(harness.stopCalls, 2);
    QCOMPARE(harness.unloadCalls, 1);
}

void PluginLifecycleSupervisorTest::
    coldUnloadFailureCanRetryUnloadOnly()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    harness.unloadSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion failed = completionFrom(completed);
    QVERIFY(!failed.success);
    QCOMPARE(failed.cleanupResponsibilities.size(), 1);
    QCOMPARE(failed.cleanupResponsibilities.first().role,
             PluginLifecycleRole::Active);
    QCOMPARE(failed.cleanupResponsibilities.first().generation, quint64(3));
    QCOMPARE(failed.cleanupResponsibilities.first().mode,
             PluginColdCleanupMode::UnloadOnly);
    QCOMPARE(failed.activeFinalState, PluginLifecycleState::Failed);
    QCOMPARE(harness.stopCalls, 1);
    QCOMPARE(harness.unloadCalls, 1);

    harness.transactionId = 202;
    harness.cleanupMode = failed.cleanupResponsibilities.first().mode;
    harness.unloadSucceeds = true;
    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Failed, false)));
    QTRY_COMPARE(completed.count(), 2);

    const PluginLifecycleCompletion retried = completionFrom(completed, 1);
    QVERIFY(retried.success);
    QCOMPARE(retried.activeFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(harness.proofCalls, 2);
    QCOMPARE(harness.stopCalls, 1);
    QCOMPARE(harness.unloadCalls, 2);
}

void PluginLifecycleSupervisorTest::
    coldUnloadRequiresNoLiveWorkProof()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    harness.includeProof = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 1);

    QVERIFY(!completionFrom(completed).success);
    QCOMPARE(harness.proofCalls, 0);
    QCOMPARE(harness.stopCalls, 0);
    QCOMPARE(harness.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    coldUnloadRejectsWhenLiveWorkRemains()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    harness.proofSucceeds = false;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QVERIFY(result.error.contains(QStringLiteral("live work")));
    QCOMPARE(harness.proofCalls, 1);
    QCOMPARE(harness.stopCalls, 0);
    QCOMPARE(harness.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    coldUnloadCanDisableGeneration()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    harness.disableAfterUnload = true;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Stopped, false)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(result.success);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Disabled);
    QCOMPARE(harness.stopCalls, 0);
    QCOMPARE(harness.unloadCalls, 1);
}

void PluginLifecycleSupervisorTest::
    duplicateColdUnloadMergesCallbacks()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness primary;
    ColdHarness duplicate;
    duplicate.transactionId = 202;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        primary.request(PluginLifecycleState::Started)));
    QVERIFY(supervisor.requestColdUnload(
        duplicate.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 2);

    QVERIFY(completionFrom(completed, 0).success);
    QVERIFY(completionFrom(completed, 1).success);
    QCOMPARE(completionFrom(completed, 0).transactionId, quint64(201));
    QCOMPARE(completionFrom(completed, 1).transactionId, quint64(202));
    QCOMPARE(primary.proofCalls, 1);
    QCOMPARE(primary.stopCalls, 1);
    QCOMPARE(primary.unloadCalls, 1);
    QCOMPARE(duplicate.proofCalls, 0);
    QCOMPARE(duplicate.stopCalls, 0);
    QCOMPARE(duplicate.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    duplicateActiveColdUnloadMergesCallbacks()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness duplicate;
    duplicate.transactionId = 202;
    int proofCalls = 0;
    int stopCalls = 0;
    int unloadCalls = 0;
    PluginColdUnloadRequest primary;
    primary.transactionId = 201;
    primary.pluginId = QStringLiteral("legacy.plugin");
    primary.generation = 3;
    primary.callbackSetId = 77;
    primary.sourceState = PluginLifecycleState::Started;
    primary.noLiveWork = [&supervisor, &duplicate,
                          &proofCalls](QString*) {
        ++proofCalls;
        return supervisor.requestColdUnload(
            duplicate.request(PluginLifecycleState::Started));
    };
    primary.stopActive = [&stopCalls](QString*) {
        ++stopCalls;
        return true;
    };
    primary.unloadActive = [&unloadCalls](QString*) {
        ++unloadCalls;
        return true;
    };
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(primary));
    QTRY_COMPARE(completed.count(), 2);

    QVERIFY(completionFrom(completed, 0).success);
    QVERIFY(completionFrom(completed, 1).success);
    QCOMPARE(completionFrom(completed, 0).transactionId, quint64(201));
    QCOMPARE(completionFrom(completed, 1).transactionId, quint64(202));
    QCOMPARE(proofCalls, 1);
    QCOMPARE(stopCalls, 1);
    QCOMPARE(unloadCalls, 1);
    QCOMPARE(duplicate.proofCalls, 0);
    QCOMPARE(duplicate.stopCalls, 0);
    QCOMPARE(duplicate.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    disableAfterUnloadCanFollowDiscoveredGeneration()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness unload;
    ColdHarness disable;
    disable.transactionId = 202;
    disable.disableAfterUnload = true;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        unload.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 1);
    QCOMPARE(completionFrom(completed).activeFinalState,
             PluginLifecycleState::Discovered);

    QVERIFY(supervisor.requestColdUnload(
        disable.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 2);

    const PluginLifecycleCompletion result = completionFrom(completed, 1);
    QVERIFY(result.success);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Disabled);
    QCOMPARE(disable.proofCalls, 0);
    QCOMPARE(disable.stopCalls, 0);
    QCOMPARE(disable.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    disableMergeDuringFinalTransitionUpdatesTarget()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness primary;
    ColdHarness disable;
    disable.transactionId = 202;
    disable.disableAfterUnload = true;
    bool merged = false;
    connect(&supervisor,
            &PluginLifecycleSupervisor::transitionRecorded,
            &supervisor,
            [&supervisor, &disable, &merged](
                const PluginLifecycleTransition& transition) {
                if (!merged
                    && transition.nextState ==
                        PluginLifecycleState::Discovered)
                {
                    merged = true;
                    QVERIFY(supervisor.requestColdUnload(
                        disable.request(PluginLifecycleState::Started)));
                }
            });
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        primary.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 2);

    QVERIFY(merged);
    QCOMPARE(completionFrom(completed, 0).transactionId, quint64(201));
    QCOMPARE(completionFrom(completed, 1).transactionId, quint64(202));
    QCOMPARE(completionFrom(completed, 0).activeFinalState,
             PluginLifecycleState::Disabled);
    QCOMPARE(completionFrom(completed, 1).activeFinalState,
             PluginLifecycleState::Disabled);
    QCOMPARE(primary.proofCalls, 1);
    QCOMPARE(primary.stopCalls, 1);
    QCOMPARE(primary.unloadCalls, 1);
    QCOMPARE(disable.proofCalls, 0);
    QCOMPARE(disable.stopCalls, 0);
    QCOMPARE(disable.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    conflictingColdUnloadDoesNotMerge_data()
{
    QTest::addColumn<QString>("conflict");
    QTest::newRow("callback-set") << QStringLiteral("callback-set");
    QTest::newRow("source-state") << QStringLiteral("source-state");
    QTest::newRow("retry-mode") << QStringLiteral("retry-mode");
}

void PluginLifecycleSupervisorTest::
    conflictingColdUnloadDoesNotMerge()
{
    QFETCH(QString, conflict);
    PluginLifecycleSupervisor supervisor;
    ColdHarness primary;
    ColdHarness conflicting;
    conflicting.transactionId = 202;
    PluginLifecycleState primarySource = PluginLifecycleState::Started;
    PluginLifecycleState conflictingSource = primarySource;

    if (conflict == QStringLiteral("callback-set"))
    {
        conflicting.callbackSetId = 78;
    }
    else if (conflict == QStringLiteral("source-state"))
    {
        conflictingSource = PluginLifecycleState::Stopped;
    }
    else
    {
        primarySource = PluginLifecycleState::Failed;
        conflictingSource = PluginLifecycleState::Failed;
        primary.cleanupMode = PluginColdCleanupMode::StopThenUnload;
        conflicting.cleanupMode = PluginColdCleanupMode::UnloadOnly;
    }

    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);
    QVERIFY(supervisor.requestColdUnload(primary.request(primarySource)));
    QVERIFY(!supervisor.requestColdUnload(
        conflicting.request(conflictingSource)));
    QTRY_COMPARE(completed.count(), 1);

    QVERIFY(completionFrom(completed).success);
    QCOMPARE(primary.proofCalls, 1);
    QCOMPARE(conflicting.proofCalls, 0);
    QCOMPARE(conflicting.stopCalls, 0);
    QCOMPARE(conflicting.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    repeatedColdUnloadAfterFinalStateIsNoOp()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness initial;
    ColdHarness repeated;
    repeated.transactionId = 202;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        initial.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 1);
    QVERIFY(completionFrom(completed).success);

    QVERIFY(supervisor.requestColdUnload(
        repeated.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 2);

    const PluginLifecycleCompletion result = completionFrom(completed, 1);
    QVERIFY(result.success);
    QCOMPARE(result.activeFinalState, PluginLifecycleState::Discovered);
    QCOMPARE(repeated.proofCalls, 0);
    QCOMPARE(repeated.stopCalls, 0);
    QCOMPARE(repeated.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    coldUnloadFinalStateIsNoOp_data()
{
    QTest::addColumn<int>("sourceState");
    QTest::newRow("discovered")
        << static_cast<int>(PluginLifecycleState::Discovered);
    QTest::newRow("disabled")
        << static_cast<int>(PluginLifecycleState::Disabled);
}

void PluginLifecycleSupervisorTest::
    coldUnloadFinalStateIsNoOp()
{
    QFETCH(int, sourceState);
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(static_cast<PluginLifecycleState>(sourceState))));
    QCOMPARE(completed.count(), 0);
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(result.success);
    QCOMPARE(result.activeFinalState,
             static_cast<PluginLifecycleState>(sourceState));
    QCOMPARE(harness.proofCalls, 0);
    QCOMPARE(harness.stopCalls, 0);
    QCOMPARE(harness.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    coldUnloadIllegalSourceRejectsWithoutCallbacks()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness harness;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        harness.request(PluginLifecycleState::Unloading, false)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QCOMPARE(result.phase, PluginLifecyclePhase::Validation);
    QCOMPARE(harness.proofCalls, 0);
    QCOMPARE(harness.stopCalls, 0);
    QCOMPARE(harness.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    publicRequestsEnforceThreadAffinity()
{
    QThread worker;
    PluginLifecycleSupervisor supervisor;
    supervisor.moveToThread(&worker);
    worker.start();

    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    ColdHarness cold;
    QVERIFY(!supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QVERIFY(!supervisor.requestColdUnload(
        cold.request(PluginLifecycleState::Started)));
    QVERIFY(!supervisor.forgetGeneration(QStringLiteral("test.plugin"), 7));
    QCOMPARE(actions.validateCalls, 0);
    QCOMPARE(cold.proofCalls, 0);

    QThread* ownerThread = QThread::currentThread();
    QVERIFY(QMetaObject::invokeMethod(
        &supervisor,
        [&supervisor, ownerThread] {
            supervisor.moveToThread(ownerThread);
        },
        Qt::BlockingQueuedConnection));
    worker.quit();
    QVERIFY(worker.wait(2000));
}

void PluginLifecycleSupervisorTest::
    synchronousDestructionDuringTransitionIsSafe()
{
    auto* supervisor = new PluginLifecycleSupervisor;
    QPointer<PluginLifecycleSupervisor> guard(supervisor);
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    connect(supervisor,
            &PluginLifecycleSupervisor::transitionRecorded,
            this,
            [supervisor](const PluginLifecycleTransition&) {
                delete supervisor;
            });

    QVERIFY(supervisor->requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_VERIFY(guard.isNull());
    QCOMPARE(actions.stageCalls, 0);
    QCOMPARE(actions.stopCalls, 0);
    QCOMPARE(actions.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    synchronousDestructionDuringCompletionIsSafe()
{
    auto* supervisor = new PluginLifecycleSupervisor;
    QPointer<PluginLifecycleSupervisor> guard(supervisor);
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    connect(supervisor,
            &PluginLifecycleSupervisor::transactionCompleted,
            this,
            [supervisor](const PluginLifecycleCompletion&) {
                delete supervisor;
            });

    QVERIFY(supervisor->requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_VERIFY(guard.isNull());
    QCOMPARE(actions.stopCalls, 1);
    QCOMPARE(actions.unloadCalls, 1);
}

void PluginLifecycleSupervisorTest::
    destroyingSupervisorWhileTimerActiveIsSafe()
{
    auto* supervisor = new PluginLifecycleSupervisor(fastPolicy());
    QPointer<PluginLifecycleSupervisor> guard(supervisor);
    FakePluginLifecycle participant;
    participant.pendingOperations = 1;
    FakeLifecycleActions actions;

    QVERIFY(supervisor->requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_VERIFY(participant.pendingCountCalls > 0);
    delete supervisor;
    QVERIFY(guard.isNull());

    QTimer settleTimer;
    settleTimer.setSingleShot(true);
    QSignalSpy settled(&settleTimer, &QTimer::timeout);
    settleTimer.start(fastPolicy().pollIntervalMs * 5);
    QTRY_COMPARE(settled.count(), 1);
    QCOMPARE(actions.stopCalls, 0);
    QCOMPARE(actions.unloadCalls, 0);
}

void PluginLifecycleSupervisorTest::
    forgetGenerationEvictsFinalColdState()
{
    PluginLifecycleSupervisor supervisor;
    ColdHarness initial;
    ColdHarness repeated;
    repeated.transactionId = 202;
    repeated.callbackSetId = 78;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestColdUnload(
        initial.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 1);
    QVERIFY(supervisor.forgetGeneration(initial.pluginId,
                                        initial.generation));
    QVERIFY(!supervisor.forgetGeneration(initial.pluginId,
                                         initial.generation));

    QVERIFY(supervisor.requestColdUnload(
        repeated.request(PluginLifecycleState::Started)));
    QTRY_COMPARE(completed.count(), 2);
    QVERIFY(completionFrom(completed, 1).success);
    QCOMPARE(repeated.proofCalls, 1);
    QCOMPARE(repeated.stopCalls, 1);
    QCOMPARE(repeated.unloadCalls, 1);
}

void PluginLifecycleSupervisorTest::
    managerCallbackExceptionsAreContained_data()
{
    QTest::addColumn<QString>("method");

    QTest::newRow("stage") << QStringLiteral("stage");
    QTest::newRow("start") << QStringLiteral("start");
    QTest::newRow("commit") << QStringLiteral("commit");
    QTest::newRow("stop") << QStringLiteral("stop");
    QTest::newRow("unload") << QStringLiteral("unload");
    QTest::newRow("rollback") << QStringLiteral("rollback");
}

void PluginLifecycleSupervisorTest::
    managerCallbackExceptionsAreContained()
{
    QFETCH(QString, method);

    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    actions.throwActions.insert(method);
    if (method == QStringLiteral("rollback"))
    {
        actions.startSucceeds = false;
    }
    QSignalSpy transitions(&supervisor,
                           &PluginLifecycleSupervisor::transitionRecorded);
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleCompletion result = completionFrom(completed);
    QVERIFY(!result.success);
    QVERIFY2(result.error.contains(method), qPrintable(result.error));
    bool foundDiagnostic = false;
    for (int index = 0; index < transitions.count(); ++index)
    {
        const PluginLifecycleTransition record =
            transitionFrom(transitions, index);
        if (!record.diagnostic.isEmpty())
        {
            foundDiagnostic = true;
            QCOMPARE(record.transactionId, quint64(41));
            QCOMPARE(record.pluginId, QStringLiteral("test.plugin"));
            QCOMPARE(record.generation,
                     record.role == PluginLifecycleRole::Active
                         ? quint64(7)
                         : quint64(8));
        }
    }
    QVERIFY(foundDiagnostic);

    if (method == QStringLiteral("stage"))
    {
        QCOMPARE(participant.beginQuiesceCalls, 0);
        QCOMPARE(participant.resumeCalls, 0);
    }
    else if (method == QStringLiteral("stop")
             || method == QStringLiteral("unload"))
    {
        QVERIFY(result.candidateCommitted);
        QCOMPARE(result.stagedFinalState, PluginLifecycleState::Started);
        QVERIFY(!result.cleanupResponsibilities.isEmpty());
    }
    else if (method == QStringLiteral("rollback"))
    {
        QCOMPARE(result.rollbackResult, PluginRollbackResult::Failed);
    }
}

void PluginLifecycleSupervisorTest::
    failureTransitionCarriesTransactionIdentityAndDiagnostic()
{
    PluginLifecycleSupervisor supervisor;
    FakePluginLifecycle participant;
    FakeLifecycleActions actions;
    actions.stopSucceeds = false;
    QSignalSpy transitions(&supervisor,
                           &PluginLifecycleSupervisor::transitionRecorded);
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&participant, &actions)));
    QTRY_COMPARE(completed.count(), 1);

    const PluginLifecycleTransition failed =
        transitionFrom(transitions, transitions.count() - 1);
    QCOMPARE(failed.transactionId, quint64(41));
    QCOMPARE(failed.pluginId, QStringLiteral("test.plugin"));
    QCOMPARE(failed.role, PluginLifecycleRole::Active);
    QCOMPARE(failed.generation, quint64(7));
    QCOMPARE(failed.previousState, PluginLifecycleState::Stopping);
    QCOMPARE(failed.nextState, PluginLifecycleState::Failed);
    QCOMPARE(failed.phase, PluginLifecyclePhase::Stopping);
    QVERIFY(failed.diagnostic.contains(QStringLiteral("stop failed")));
}

void PluginLifecycleSupervisorTest::
    queuedTransactionsRemainTokenIsolated()
{
    PluginLifecycleSupervisor supervisor(fastPolicy());
    FakePluginLifecycle firstParticipant;
    firstParticipant.pendingOperations = 1;
    FakeLifecycleActions firstActions;
    FakePluginLifecycle secondParticipant;
    FakeLifecycleActions secondActions;
    QSignalSpy completed(&supervisor,
                         &PluginLifecycleSupervisor::transactionCompleted);

    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&firstParticipant, &firstActions, 100,
                           QStringLiteral("first.plugin"))));
    QVERIFY(supervisor.requestUpgrade(
        testUpgradeRequest(&secondParticipant, &secondActions, 101,
                           QStringLiteral("second.plugin"))));
    QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 2, 3000);

    QCOMPARE(completionFrom(completed, 0).transactionId, quint64(100));
    QVERIFY(!completionFrom(completed, 0).success);
    QCOMPARE(completionFrom(completed, 1).transactionId, quint64(101));
    QVERIFY(completionFrom(completed, 1).success);
    QCOMPARE(firstParticipant.cancelCalls, 1);
    QCOMPARE(secondParticipant.cancelCalls, 0);

    QTimer settleTimer;
    settleTimer.setSingleShot(true);
    QSignalSpy settled(&settleTimer, &QTimer::timeout);
    settleTimer.start(fastPolicy().pollIntervalMs * 4);
    QTRY_COMPARE(settled.count(), 1);
    QCOMPARE(completed.count(), 2);
    QCOMPARE(secondParticipant.pendingCountCalls, 1);
}

QTEST_GUILESS_MAIN(PluginLifecycleSupervisorTest)

#include "tst_pluginlifecyclesupervisor.moc"
