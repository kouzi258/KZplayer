#ifndef IUSERDATASYNCSERVICE_H
#define IUSERDATASYNCSERVICE_H

#include "AccountSyncTypes.h"
#include "HostMediaTrack.h"

#include <QtPlugin>
#include <functional>

class QObject;

class IUserDataSyncService
{
public:
    virtual ~IUserDataSyncService() = default;
    virtual UserDataSyncSnapshot snapshot() const = 0;
    virtual void synchronize() = 0;
    virtual bool setFavorite(
        const HostMediaTrack& track,
        bool liked,
        QString* errorMessage = nullptr) = 0;
    virtual bool keepFavoriteOnDevice(
        const QString& mediaId,
        QString* errorMessage = nullptr) = 0;
    virtual bool hideFavoriteOnDevice(
        const QString& mediaId,
        QString* errorMessage = nullptr) = 0;
    virtual QList<SyncedInboxMessage> inbox() const = 0;
    virtual int unreadInboxCount() const = 0;
    virtual bool markInboxRead(
        const QString& messageId,
        QString* errorMessage = nullptr) = 0;
    virtual bool archiveInboxMessage(
        const QString& messageId,
        QString* errorMessage = nullptr) = 0;
    virtual void observe(QObject* context, std::function<void()> observer) = 0;
};

#define IUSERDATASYNCSERVICE_IID "com.qtmusic.IUserDataSyncService/1.0"
Q_DECLARE_INTERFACE(IUserDataSyncService, IUSERDATASYNCSERVICE_IID)

#endif // IUSERDATASYNCSERVICE_H
