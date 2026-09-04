#ifndef ILANCONNECTIONSERVICE_H
#define ILANCONNECTIONSERVICE_H

#include "lan_connection/lanconnectiontypes.h"

#include <functional>
#include <QtPlugin>

class QObject;

class ILanConnectionService
{
public:
    virtual ~ILanConnectionService() = default;

    virtual QList<LanServerCandidate> candidates() const = 0;
    virtual int pendingOperationCount() const { return -1; }
    virtual void cancelPendingOperations() {}
    virtual LanConnectionState state(const QString& serverId) const = 0;
    virtual void startDiscovery() = 0;
    virtual void addManualAddress(const QString& address) = 0;
    virtual void connectToServer(const QString& serverId) = 0;
    virtual void pair(const QString& serverId,
                      const QString& code,
                      bool acceptObservedFingerprint) = 0;
    virtual void forget(const QString& serverId) = 0;
    virtual LanRequestContext requestContext(const QString& serverId) const = 0;
    virtual QByteArray observedFingerprint(const QString& serverId) const = 0;
    virtual QString statusMessage(const QString& serverId) const = 0;
    virtual void observe(
        QObject* context,
        std::function<void()> observer) = 0;
};

#define ILANCONNECTIONSERVICE_IID \
    "com.qtmusic.ILanConnectionService/2.0"
Q_DECLARE_INTERFACE(ILanConnectionService,
                    ILANCONNECTIONSERVICE_IID)

#endif // ILANCONNECTIONSERVICE_H
