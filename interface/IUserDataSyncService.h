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
    virtual QList<SyncedInboxMessage> archivedInbox() const { return {}; }
    virtual bool restoreInboxMessage(const QString&, QString* errorMessage = nullptr)
    {
        if (errorMessage) *errorMessage = QStringLiteral("当前服务不支持恢复站内信");
        return false;
    }
    virtual bool deleteInboxMessage(const QString&, QString* errorMessage = nullptr)
    {
        if (errorMessage) *errorMessage = QStringLiteral("当前服务不支持删除站内信");
        return false;
    }
    virtual bool markAllInboxRead(QString* errorMessage = nullptr)
    {
        if (errorMessage) *errorMessage = QStringLiteral("当前服务不支持全部已读");
        return false;
    }
};

#define IUSERDATASYNCSERVICE_IID "com.qtmusic.IUserDataSyncService/1.0"
Q_DECLARE_INTERFACE(IUserDataSyncService, IUSERDATASYNCSERVICE_IID)

#endif // IUSERDATASYNCSERVICE_H
