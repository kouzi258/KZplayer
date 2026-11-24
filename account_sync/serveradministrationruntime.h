#ifndef SERVERADMINISTRATIONRUNTIME_H
#define SERVERADMINISTRATIONRUNTIME_H

#include "interface/IServerAdministrationService.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <memory>

class AccountSessionRuntime;
class ILanConnectionService;
class IHostMediaActions;
class QJsonObject;
class QNetworkReply;

class ServerAdministrationRuntime final
    : public QObject,
      public IServerAdministrationService
{
    Q_OBJECT
    Q_INTERFACES(IServerAdministrationService)

public:
    ServerAdministrationRuntime(
        ILanConnectionService* connections,
        AccountSessionRuntime* accountSession,
        QObject* parent = nullptr);
    ServerAdministrationRuntime(
        ILanConnectionService* connections,
        AccountSessionRuntime* accountSession,
        QNetworkAccessManager* network,
        QObject* parent);

    ServerAdministrationSnapshot snapshot() const override;
    void loadBootstrapStatus(const QString& serverId) override;
    void initializeOwner(const QString& serverId, const QString& code,
                         const QString& username, const QString& password) override;
    void createUser(const QString& username,
                    const QString& displayName,
                    const QString& password) override;
    void loadUsers() override;
    void loadDevices() override;
    void revokeDevice(const QString& deviceId) override;
    void setAdministrator(const QString& userId, bool enabled) override;
    void createInvitation() override;
    void sendInboxMessage(const AdminInboxDraft& draft) override;
    void loadPendingUploads() override;
    void previewUpload(const QString& uploadId) override;
    void approveUpload(const QString& uploadId,
                       const QString& operationId) override;
    void rejectUpload(const QString& uploadId,
                      const QString& operationId,
                      const QString& reason) override;
    void retryUpload(const QString& uploadId,
                     const QString& operationId,
                     const QString& reason = {}) override;
    void observe(QObject* context, std::function<void()> observer) override;
    void setMediaActions(IHostMediaActions* mediaActions);

private:
    struct Observer
    {
        QPointer<QObject> context;
        std::function<void()> callback;
    };

    void refreshAuthorization();
    void invalidateRequests();
    void request(const QString& path, const QJsonObject* body,
                 bool accountRequired,
                 std::function<void(const QJsonObject&)> accept);
    void applyAdminStatus(const QJsonObject& payload);
    void applyUploads(const QJsonObject& payload);
    void completeUploadCommand(const QJsonObject& payload);
    void fail(const QString& message);
    void notifyObservers();

    ILanConnectionService* m_connections = nullptr;
    AccountSessionRuntime* m_accountSession = nullptr;
    std::unique_ptr<QNetworkAccessManager> m_ownedNetwork;
    QNetworkAccessManager* m_network = nullptr;
    IHostMediaActions* m_mediaActions = nullptr;
    ServerAdministrationSnapshot m_snapshot;
    QString m_accountIdentity;
    QPointer<QNetworkReply> m_reply;
    quint64 m_generation = 0;
    QList<Observer> m_observers;
};

#endif // SERVERADMINISTRATIONRUNTIME_H
