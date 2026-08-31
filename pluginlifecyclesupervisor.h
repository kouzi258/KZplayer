#ifndef PLUGINLIFECYCLESUPERVISOR_H
#define PLUGINLIFECYCLESUPERVISOR_H

#include "interface/IPluginLifecycleParticipant.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QString>

#include <functional>
#include <memory>

enum class PluginLifecycleState
{
    Discovered,
    Loaded,
    Initialized,
    Starting,
    Started,
    Staging,
    Quiescing,
    Stopping,
    Stopped,
    Unloading,
    RollingBack,
    Failed,
    Disabled
};

enum class PluginLifecycleRole
{
    Active,
    Candidate
};

enum class PluginLifecyclePhase
{
    Validation,
    Staging,
    Quiescing,
    Starting,
    Committing,
    Stopping,
    Unloading,
    RollingBack,
    Complete
};

enum class PluginRollbackResult
{
    NotRequired,
    Succeeded,
    Failed
};

enum class PluginColdCleanupMode
{
    InferFromState,
    StopThenUnload,
    UnloadOnly
};

struct PluginLifecyclePolicy
{
    int quiesceTimeoutMs = 3000;
    int cancellationGraceMs = 1000;
    int pollIntervalMs = 25;
};

using PluginLifecycleAction = std::function<bool(QString* error)>;

struct PluginLifecycleCallbacks
{
    PluginLifecycleAction stageCandidate;
    PluginLifecycleAction startCandidate;
    PluginLifecycleAction stopActive;
    PluginLifecycleAction unloadActive;
    PluginLifecycleAction commitCandidate;
    PluginLifecycleAction rollbackCandidate;
};

struct PluginUpgradeRequest
{
    quint64 transactionId = 0;
    QString pluginId;
    quint64 activeGeneration = 0;
    quint64 stagedGeneration = 0;
    PluginLifecycleState sourceState = PluginLifecycleState::Started;
    QPointer<QObject> participantObject;
    PluginLifecycleAction validateActiveGeneration;
    PluginLifecycleCallbacks callbacks;
};

struct PluginColdUnloadRequest
{
    quint64 transactionId = 0;
    QString pluginId;
    quint64 generation = 0;
    quint64 callbackSetId = 0;
    PluginLifecycleState sourceState = PluginLifecycleState::Started;
    PluginColdCleanupMode cleanupMode =
        PluginColdCleanupMode::InferFromState;
    bool disableAfterUnload = false;
    PluginLifecycleAction noLiveWork;
    PluginLifecycleAction stopActive;
    PluginLifecycleAction unloadActive;
};

struct PluginLifecycleTransitionDecision
{
    bool allowed = false;
    bool changed = false;
    QString error;
};

struct PluginLifecycleTransition
{
    quint64 transactionId = 0;
    QString pluginId;
    quint64 generation = 0;
    PluginLifecycleRole role = PluginLifecycleRole::Active;
    PluginLifecyclePhase phase = PluginLifecyclePhase::Validation;
    PluginLifecycleState previousState = PluginLifecycleState::Discovered;
    PluginLifecycleState nextState = PluginLifecycleState::Discovered;
    QString diagnostic;
};

struct PluginCleanupResponsibility
{
    PluginLifecycleRole role = PluginLifecycleRole::Active;
    quint64 generation = 0;
    PluginColdCleanupMode mode =
        PluginColdCleanupMode::InferFromState;
};

struct PluginLifecycleCompletion
{
    quint64 transactionId = 0;
    QString pluginId;
    quint64 activeGeneration = 0;
    quint64 stagedGeneration = 0;
    PluginLifecycleState activeFinalState = PluginLifecycleState::Discovered;
    PluginLifecycleState stagedFinalState = PluginLifecycleState::Discovered;
    PluginLifecyclePhase phase = PluginLifecyclePhase::Validation;
    bool candidateCommitted = false;
    QList<PluginCleanupResponsibility> cleanupResponsibilities;
    bool success = false;
    QString error;
    PluginRollbackResult rollbackResult = PluginRollbackResult::NotRequired;
};

Q_DECLARE_METATYPE(PluginLifecycleState)
Q_DECLARE_METATYPE(PluginLifecycleRole)
Q_DECLARE_METATYPE(PluginLifecyclePhase)
Q_DECLARE_METATYPE(PluginRollbackResult)
Q_DECLARE_METATYPE(PluginColdCleanupMode)
Q_DECLARE_METATYPE(PluginCleanupResponsibility)
Q_DECLARE_METATYPE(PluginLifecycleTransition)
Q_DECLARE_METATYPE(PluginLifecycleCompletion)

class PluginLifecycleSupervisor final : public QObject
{
    Q_OBJECT

public:
    explicit PluginLifecycleSupervisor(
        const PluginLifecyclePolicy& policy = {},
        QObject* parent = nullptr);

    bool requestUpgrade(const PluginUpgradeRequest& request);
    bool requestColdUnload(const PluginColdUnloadRequest& request);
    bool forgetGeneration(const QString& pluginId, quint64 generation);

    static PluginLifecycleTransitionDecision transitionDecision(
        PluginLifecycleState from,
        PluginLifecycleState to);
    static bool isTransitionAllowed(PluginLifecycleState from,
                                    PluginLifecycleState to);

signals:
    void transitionRecorded(const PluginLifecycleTransition& transition);
    void transactionCompleted(const PluginLifecycleCompletion& completion);

private:
    enum class ColdMergeResult
    {
        NoMatch,
        Merged,
        Conflict
    };

    enum class OperationKind
    {
        Upgrade,
        ColdUnload
    };

    struct PendingOperation
    {
        OperationKind kind = OperationKind::Upgrade;
        PluginUpgradeRequest upgrade;
        PluginColdUnloadRequest coldUnload;
        QList<quint64> mergedTransactionIds;
        bool upgradeParticipantWasPresent = false;
    };

    struct ActiveOperation
    {
        PendingOperation operation;
        quint64 token = 0;
        PluginLifecycleState activeState = PluginLifecycleState::Started;
        PluginLifecycleState stagedState = PluginLifecycleState::Discovered;
        PluginLifecyclePhase phase = PluginLifecyclePhase::Validation;
        QDeadlineTimer quiesceDeadline;
        QDeadlineTimer graceDeadline;
        bool cancellationIssued = false;
        bool candidateCommitted = false;
    };

    void scheduleNext();
    void beginNext();
    void beginUpgrade(quint64 token);
    void stageCandidate(quint64 token);
    void beginQuiesce(quint64 token);
    void pollQuiesce(quint64 token);
    void startAndCommitCandidate(quint64 token);
    void cleanupActiveGeneration(quint64 token);
    void beginColdUnload(quint64 token);
    bool transition(PluginLifecycleRole role,
                    PluginLifecycleState nextState,
                    PluginLifecyclePhase phase,
                    const QString& diagnostic,
                    QString* error);
    static bool invokeAction(const PluginLifecycleAction& action,
                             const QString& actionName,
                             QString* error);
    bool callCanHotReload(bool* hotReloadable, QString* error);
    bool callBeginQuiesce(const QDeadlineTimer& deadline,
                          bool* accepted,
                          QString* error);
    bool callPendingOperationCount(int* pending, QString* error);
    bool callCancelPendingOperations(QString* error);
    bool callResumeAfterRollback(bool* resumed, QString* error);
    bool isOnOwnerThread() const;
    bool hasOperationForPlugin(const QString& pluginId) const;
    bool tokenIsActive(quint64 token) const;
    void queueStep(quint64 token,
                   std::function<void(quint64)> step);
    void failBeforeQuiesce(const QString& error,
                           PluginLifecyclePhase failurePhase);
    void failBeforeCommit(const QString& error,
                          PluginLifecyclePhase failurePhase);
    void failCommittedCleanup(const QString& error,
                              PluginLifecyclePhase failurePhase);
    void failColdUnload(const QString& error,
                        PluginLifecyclePhase failurePhase);
    void rejectCurrent(const QString& error);
    void completeCurrent();
    PluginLifecycleCompletion completionSnapshot() const;
    void finish(const PluginLifecycleCompletion& completion);
    quint64 currentTransactionId() const;
    QString currentPluginId() const;
    quint64 activeGeneration() const;
    quint64 stagedGeneration() const;
    static QString coldOperationKey(const QString& pluginId,
                                    quint64 generation);
    ColdMergeResult mergeColdUnloadRequest(
        const PluginColdUnloadRequest& request);

    PluginLifecyclePolicy m_policy;
    QQueue<PendingOperation> m_operations;
    std::unique_ptr<ActiveOperation> m_active;
    QHash<QString, PluginLifecycleState> m_finalColdStates;
    quint64 m_nextToken = 1;
    bool m_nextScheduled = false;
};

#endif // PLUGINLIFECYCLESUPERVISOR_H
