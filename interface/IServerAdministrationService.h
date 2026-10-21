#ifndef ISERVERADMINISTRATIONSERVICE_H
#define ISERVERADMINISTRATIONSERVICE_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QtPlugin>
#include <functional>

class QObject;

struct ServerAdminUser
{
    QString userId;
    QString username;
    QString displayName;
    QStringList roles;
    bool disabled = false;
};

struct ServerAdminDevice
{
    QString deviceId;
    QString displayName;
    QString lastSeen;
    bool revoked = false;
};

struct AdminInboxDraft
{
    QString recipientUserId;
    QString subject;
    QString body;
};

struct ServerAdminUpload
{
    QString uploadId;
    QString uploader;
    QString originalName;
    qint64 size = 0;
    QString submittedAt;
    QString state;
    QString failureDetail;
};

struct ServerAdministrationSnapshot
{
    QString serverId;
    bool statusKnown = false;
    bool initialized = false;
    bool authorized = false;
    bool busy = false;
    QStringList capabilities;
    QList<ServerAdminUser> users;
    QList<ServerAdminDevice> devices;
    QList<ServerAdminUpload> uploads;
    QStringList auditSummaries;
    QString statusMessage;
    QString errorMessage;
};

class IServerAdministrationService
{
public:
    virtual ~IServerAdministrationService() = default;
    virtual ServerAdministrationSnapshot snapshot() const = 0;
    virtual void loadBootstrapStatus(const QString& serverId) = 0;
    virtual void initializeOwner(const QString& serverId, const QString& code,
                                 const QString& username, const QString& password) = 0;
    virtual void createUser(const QString& username,
                            const QString& displayName,
                            const QString& password) = 0;
    virtual void loadUsers() = 0;
    virtual void loadDevices() = 0;
    virtual void revokeDevice(const QString& deviceId) = 0;
    virtual void setAdministrator(const QString& userId, bool enabled) = 0;
    virtual void createInvitation() = 0;
    virtual void sendInboxMessage(const AdminInboxDraft& draft) = 0;
    virtual void loadPendingUploads() = 0;
    virtual void previewUpload(const QString& uploadId) = 0;
    virtual void approveUpload(const QString& uploadId,
                               const QString& operationId) = 0;
    virtual void rejectUpload(const QString& uploadId,
                              const QString& operationId,
                              const QString& reason) = 0;
    virtual void retryUpload(const QString& uploadId,
                             const QString& operationId,
                             const QString& reason = {}) = 0;
    virtual void observe(QObject* context, std::function<void()> observer) = 0;
};

#define ISERVERADMINISTRATIONSERVICE_IID \
    "com.qtmusic.IServerAdministrationService/1.1"
Q_DECLARE_INTERFACE(IServerAdministrationService,
                    ISERVERADMINISTRATIONSERVICE_IID)

#endif // ISERVERADMINISTRATIONSERVICE_H
