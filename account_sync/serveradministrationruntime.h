#ifndef SERVERADMINISTRATIONRUNTIME_H
#define SERVERADMINISTRATIONRUNTIME_H

#include "interface/IServerAdministrationService.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <memory>

class AccountSessionRuntime;
class ILanConnectionService;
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
    void loadUsers() override;
    void loadDevices() override;
    void revokeDevice(const QString& deviceId) override;
    void setAdministrator(const QString& userId, bool enabled) override;
    void createInvitation() override;
    void sendInboxMessage(const AdminInboxDraft& draft) override;
    void observe(QObject* context, std::function<void()> observer) override;

private:
    struct Observer
    {
        QPointer<QObject> context;
        std::function<void()> callback;
    };

    void refreshAuthorization();
    void request(const QString& path, const QJsonObject* body,
                 bool accountRequired,
                 std::function<void(const QJsonObject&)> accept);
    void applyAdminStatus(const QJsonObject& payload);
    void fail(const QString& message);
    void notifyObservers();

    ILanConnectionService* m_connections = nullptr;
    AccountSessionRuntime* m_accountSession = nullptr;
    std::unique_ptr<QNetworkAccessManager> m_ownedNetwork;
    QNetworkAccessManager* m_network = nullptr;
    ServerAdministrationSnapshot m_snapshot;
    QList<Observer> m_observers;
};

#endif // SERVERADMINISTRATIONRUNTIME_H
