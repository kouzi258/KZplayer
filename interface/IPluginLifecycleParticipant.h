#ifndef IPLUGINLIFECYCLEPARTICIPANT_H
#define IPLUGINLIFECYCLEPARTICIPANT_H

#include <QDeadlineTimer>
#include <QtPlugin>

class IPluginLifecycleParticipant
{
public:
    virtual ~IPluginLifecycleParticipant() = default;

    virtual bool canHotReload() const = 0;
    virtual bool beginQuiesce(const QDeadlineTimer& deadline) = 0;
    virtual int pendingOperationCount() const = 0;
    virtual void cancelPendingOperations() = 0;
    virtual bool resumeAfterRollback() = 0;
};

#define IPLUGINLIFECYCLEPARTICIPANT_IID \
    "org.qtmusic.IPluginLifecycleParticipant/1.0"

Q_DECLARE_INTERFACE(IPluginLifecycleParticipant,
                    IPLUGINLIFECYCLEPARTICIPANT_IID)

#endif // IPLUGINLIFECYCLEPARTICIPANT_H
