#ifndef IACCOUNTSESSIONSERVICE_H
#define IACCOUNTSESSIONSERVICE_H

#include "AccountSyncTypes.h"

#include <QtPlugin>
#include <functional>

class QObject;

class IAccountSessionService
{
public:
    virtual ~IAccountSessionService() = default;
    virtual AccountSessionSnapshot snapshot() const = 0;
    virtual void login(
        const QString& serverId,
        const QString& username,
        const QString& password,
        bool remember) = 0;
    virtual void logout() = 0;
    virtual void observe(QObject* context, std::function<void()> observer) = 0;
    // 1.1: append-only extension; registration needs a trusted paired device.
    virtual bool canRegister(const QString& serverId) const { Q_UNUSED(serverId); return false; }
    virtual void registerAccount(const QString& serverId, const QString& username,
                                 const QString& displayName, const QString& password,
                                 bool remember)
    {
        Q_UNUSED(serverId); Q_UNUSED(username); Q_UNUSED(displayName);
        Q_UNUSED(password); Q_UNUSED(remember);
    }
};

#define IACCOUNTSESSIONSERVICE_IID "com.qtmusic.IAccountSessionService/1.0"
Q_DECLARE_INTERFACE(IAccountSessionService, IACCOUNTSESSIONSERVICE_IID)

#endif // IACCOUNTSESSIONSERVICE_H
