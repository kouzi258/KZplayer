#ifndef FAKEPLUGINLIFECYCLE_H
#define FAKEPLUGINLIFECYCLE_H

#include "interface/IPluginLifecycleParticipant.h"
#include "pluginlifecyclesupervisor.h"

#include <QObject>
#include <QSet>
#include <QStringList>

#include <stdexcept>
#include <functional>

class FakePluginLifecycle final : public QObject,
                                  public IPluginLifecycleParticipant
{
    Q_OBJECT
    Q_INTERFACES(IPluginLifecycleParticipant)

public:
    bool canHotReload() const override
    {
        ++canHotReloadCalls;
        participantCalls.append(QStringLiteral("canHotReload"));
        throwIf(throwCanHotReload, "canHotReload");
        const bool result = hotReloadable;
        if (selfDestroyMethod == QStringLiteral("canHotReload"))
        {
            delete const_cast<FakePluginLifecycle*>(this);
        }
        return result;
    }

    bool beginQuiesce(const QDeadlineTimer& deadline) override
    {
        ++beginQuiesceCalls;
        participantCalls.append(QStringLiteral("beginQuiesce"));
        if (sharedCallbackOrder)
        {
            sharedCallbackOrder->append(QStringLiteral("beginQuiesce"));
        }
        receivedDeadline = deadline;
        deadlineRemainingAtBegin = deadline.remainingTime();
        throwIf(throwBeginQuiesce, "beginQuiesce");
        const bool result = beginQuiesceSucceeds;
        if (selfDestroyMethod == QStringLiteral("beginQuiesce"))
        {
            delete this;
        }
        return result;
    }

    int pendingOperationCount() const override
    {
        ++pendingCountCalls;
        participantCalls.append(QStringLiteral("pendingOperationCount"));
        if (pendingOperationObserved)
        {
            pendingOperationObserved();
        }
        throwIf(throwPendingOperationCount, "pendingOperationCount");
        const int result = pendingOperations;
        if (selfDestroyMethod == QStringLiteral("pendingOperationCount"))
        {
            delete const_cast<FakePluginLifecycle*>(this);
        }
        return result;
    }

    void cancelPendingOperations() override
    {
        ++cancelCalls;
        participantCalls.append(QStringLiteral("cancelPendingOperations"));
        throwIf(throwCancelPendingOperations, "cancelPendingOperations");
        if (cancelDrainsOperations)
        {
            pendingOperations = 0;
        }
        if (selfDestroyMethod == QStringLiteral("cancelPendingOperations"))
        {
            delete this;
        }
    }

    bool resumeAfterRollback() override
    {
        ++resumeCalls;
        participantCalls.append(QStringLiteral("resumeAfterRollback"));
        throwIf(throwResumeAfterRollback, "resumeAfterRollback");
        const bool result = resumeSucceeds;
        if (selfDestroyMethod == QStringLiteral("resumeAfterRollback"))
        {
            delete this;
        }
        return result;
    }

    bool hotReloadable = true;
    bool beginQuiesceSucceeds = true;
    bool cancelDrainsOperations = false;
    bool resumeSucceeds = true;
    bool throwCanHotReload = false;
    bool throwBeginQuiesce = false;
    bool throwPendingOperationCount = false;
    bool throwCancelPendingOperations = false;
    bool throwResumeAfterRollback = false;
    int pendingOperations = 0;
    mutable int canHotReloadCalls = 0;
    int beginQuiesceCalls = 0;
    mutable int pendingCountCalls = 0;
    int cancelCalls = 0;
    int resumeCalls = 0;
    QDeadlineTimer receivedDeadline;
    qint64 deadlineRemainingAtBegin = -1;
    mutable QStringList participantCalls;
    QStringList* sharedCallbackOrder = nullptr;
    std::function<void()> pendingOperationObserved;
    QString selfDestroyMethod;

private:
    static void throwIf(bool shouldThrow, const char* method)
    {
        if (shouldThrow)
        {
            throw std::runtime_error(method);
        }
    }
};

struct FakeLifecycleActions
{
    PluginLifecycleAction validateActiveGenerationCallback()
    {
        return action(validateCalls, validateSucceeds,
                      QStringLiteral("validate"),
                      QStringLiteral("active generation changed"));
    }

    PluginLifecycleCallbacks callbacks()
    {
        PluginLifecycleCallbacks result;
        result.stageCandidate = action(stageCalls, stageSucceeds,
                                       QStringLiteral("stage"),
                                       QStringLiteral("stage failed"));
        result.startCandidate = action(startCalls, startSucceeds,
                                       QStringLiteral("start"),
                                       QStringLiteral("start failed"));
        result.stopActive = action(stopCalls, stopSucceeds,
                                   QStringLiteral("stop"),
                                   QStringLiteral("stop failed"));
        result.unloadActive = action(unloadCalls, unloadSucceeds,
                                     QStringLiteral("unload"),
                                     QStringLiteral("unload failed"));
        result.commitCandidate = action(commitCalls, commitSucceeds,
                                        QStringLiteral("commit"),
                                        QStringLiteral("commit failed"));
        result.rollbackCandidate = action(rollbackCalls, rollbackSucceeds,
                                          QStringLiteral("rollback"),
                                          QStringLiteral("rollback failed"));
        return result;
    }

    int stageCalls = 0;
    int startCalls = 0;
    int stopCalls = 0;
    int unloadCalls = 0;
    int commitCalls = 0;
    int rollbackCalls = 0;
    int validateCalls = 0;
    bool stageSucceeds = true;
    bool startSucceeds = true;
    bool stopSucceeds = true;
    bool unloadSucceeds = true;
    bool commitSucceeds = true;
    bool rollbackSucceeds = true;
    bool validateSucceeds = true;
    QStringList callOrder;
    QStringList* sharedCallbackOrder = nullptr;
    QSet<QString> throwActions;

private:
    PluginLifecycleAction action(int& count,
                                 bool& succeeds,
                                 const QString& name,
                                 const QString& failure)
    {
        return [this, &count, &succeeds, name, failure](QString* error) {
            ++count;
            callOrder.append(name);
            if (sharedCallbackOrder)
            {
                sharedCallbackOrder->append(name);
            }
            if (throwActions.contains(name))
            {
                throw std::runtime_error(name.toStdString());
            }
            if (!succeeds && error)
            {
                *error = failure;
            }
            return succeeds;
        };
    }
};

inline PluginUpgradeRequest testUpgradeRequest(
    FakePluginLifecycle* participant,
    FakeLifecycleActions* actions,
    quint64 transactionId = 41,
    const QString& pluginId = QStringLiteral("test.plugin"))
{
    PluginUpgradeRequest request;
    request.transactionId = transactionId;
    request.pluginId = pluginId;
    request.activeGeneration = 7;
    request.stagedGeneration = 8;
    request.sourceState = PluginLifecycleState::Started;
    request.participantObject = participant;
    request.validateActiveGeneration =
        actions->validateActiveGenerationCallback();
    request.callbacks = actions->callbacks();
    return request;
}

#endif // FAKEPLUGINLIFECYCLE_H
