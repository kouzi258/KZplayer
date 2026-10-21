#ifndef ACCOUNTSESSIONRUNTIME_H
#define ACCOUNTSESSIONRUNTIME_H

#include "accountcredentialstore.h"
#include "interface/IAccountSessionService.h"
#include "interface/ILanConnectionService.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <QSet>
#include <QUrl>
#include <memory>

class QJsonObject;
class QNetworkReply;

class AccountSessionRuntime final : public QObject, public IAccountSessionService
{
    Q_OBJECT
    Q_INTERFACES(IAccountSessionService)

public:
    AccountSessionRuntime(
        ILanConnectionService* connections,
        std::unique_ptr<IAccountCredentialStore> credentialStore,
        QObject* parent = nullptr);
    AccountSessionRuntime(
        ILanConnectionService* connections,
        std::unique_ptr<IAccountCredentialStore> credentialStore,
        QNetworkAccessManager* network,
        QObject* parent);

    AccountSessionSnapshot snapshot() const override;
    void login(const QString& serverId, const QString& username,
               const QString& password, bool remember) override;
    void logout() override;
    void observe(QObject* context, std::function<void()> observer) override;
    bool canRegister(const QString& serverId) const override;
    void registerAccount(const QString& serverId, const QString& username,
                         const QString& displayName, const QString& password,
                         bool remember) override;

    void ensureAccessToken(bool forceRefresh = false);
    LanRequestContext accountRequestContext() const;
    QUrl serverBaseUrl() const;
    bool restore(const QString& serverId, QString* errorMessage = nullptr);

private:
    struct Observer
    {
        QPointer<QObject> context;
        std::function<void()> callback;
    };

    QUrl baseUrl(const QString& serverId) const;
    void authenticate(const QString& serverId, const QString& username,
                      const QString& password, bool remember,
                      bool registering, const QString& displayName = {});
    bool startRefresh();
    void handleSessionReply(
        QNetworkReply* reply,
        bool refreshing,
        quint64 generation,
        const LanRequestContext& deviceContext,
        const QString& requestRejection,
        bool registering = false);
    bool adoptPayload(const QJsonObject& payload, QString* errorMessage);
    void fail(const QString& message, bool discardCredential = false);
    void tryAutomaticRestore();
    void cancelPendingRequest();
    void notifyObservers();
    void clearCredential();

    ILanConnectionService* m_connections = nullptr;
    std::unique_ptr<IAccountCredentialStore> m_store;
    std::unique_ptr<QNetworkAccessManager> m_ownedNetwork;
    QNetworkAccessManager* m_network = nullptr;
    AccountSessionSnapshot m_snapshot;
    AccountCredential m_credential;
    LanRequestContext m_sessionDeviceContext;
    QList<Observer> m_observers;
    QPointer<QNetworkReply> m_pendingReply;
    QSet<QString> m_restoreAttempts;
    quint64 m_generation = 0;
    bool m_automaticRestoreAllowed = true;
    bool m_remember = false;
    bool m_refreshInFlight = false;
};

#endif // ACCOUNTSESSIONRUNTIME_H
