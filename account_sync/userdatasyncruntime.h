#ifndef USERDATASYNCRUNTIME_H
#define USERDATASYNCRUNTIME_H

#include "interface/IUserDataSyncService.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <QSet>
#include <memory>

class AccountSessionRuntime;
class LibraryUserDataCoordinator;
class QJsonObject;
class QNetworkReply;

class UserDataSyncRuntime final : public QObject, public IUserDataSyncService
{
    Q_OBJECT
    Q_INTERFACES(IUserDataSyncService)

public:
    UserDataSyncRuntime(
        AccountSessionRuntime* accountSession,
        LibraryUserDataCoordinator* coordinator,
        QObject* parent = nullptr);
    UserDataSyncRuntime(
        AccountSessionRuntime* accountSession,
        LibraryUserDataCoordinator* coordinator,
        QNetworkAccessManager* network,
        QObject* parent);

    UserDataSyncSnapshot snapshot() const override;
    void synchronize() override;
    bool setFavorite(
        const HostMediaTrack& track,
        bool liked,
        QString* errorMessage = nullptr) override;
    bool keepFavoriteOnDevice(
        const QString& mediaId,
        QString* errorMessage = nullptr) override;
    bool hideFavoriteOnDevice(
        const QString& mediaId,
        QString* errorMessage = nullptr) override;
    QList<SyncedInboxMessage> inbox() const override;
    QList<SyncedInboxMessage> archivedInbox() const override;
    int unreadInboxCount() const override;
    bool markInboxRead(
        const QString& messageId,
        QString* errorMessage = nullptr) override;
    bool archiveInboxMessage(
        const QString& messageId,
        QString* errorMessage = nullptr) override;
    bool restoreInboxMessage(const QString& messageId, QString* errorMessage = nullptr) override;
    bool deleteInboxMessage(const QString& messageId, QString* errorMessage = nullptr) override;
    bool markAllInboxRead(QString* errorMessage = nullptr) override;
    void observe(QObject* context, std::function<void()> observer) override;
    // Optional async prerequisite (e.g. a mobile catalog refresh). Returning false
    // defers this pass; the owner calls synchronize() once its prerequisite is ready.
    void setSynchronizationPrerequisite(std::function<bool()> prerequisite);

private:
    struct Observer
    {
        QPointer<QObject> context;
        std::function<void()> callback;
    };

    void uploadPending();
    void beginSynchronization(bool retainAuthorizationRetry);
    bool recoverUnauthorized(int status, const QString& rejection, const QString& error);
    void pullChanges();
    void requestBootstrap();
    void requestInbox(const QString& before = {});
    void handleSessionChanged();
    bool acceptReply(QNetworkReply* reply, quint64 generation);
    bool updateInboxMessage(
        const QString& messageId,
        const std::function<void(SyncedInboxMessage&)>& update,
        QString* errorMessage);
    void handleUploadReply(QNetworkReply* reply, const QString& rejection);
    void handleChangesReply(QNetworkReply* reply, const QString& rejection);
    void handleBootstrapReply(QNetworkReply* reply, const QString& rejection);
    void handleInboxReply(QNetworkReply* reply, const QString& rejection);
    QNetworkReply* post(const QString& path, const QJsonObject& body,
                        std::shared_ptr<QString> rejection);
    QNetworkReply* get(const QString& path, std::shared_ptr<QString> rejection);
    void finish();
    void fail(const QString& message);
    void refreshSnapshot();
    void notifyObservers();

    AccountSessionRuntime* m_accountSession = nullptr;
    LibraryUserDataCoordinator* m_coordinator = nullptr;
    std::unique_ptr<QNetworkAccessManager> m_ownedNetwork;
    QNetworkAccessManager* m_network = nullptr;
    UserDataSyncSnapshot m_snapshot;
    QList<Observer> m_observers;
    bool m_repeatRequested = false;
    bool m_waitingForSession = false;
    bool m_authorizationRetried = false;
    bool m_resumeAuthorizationRetry = false;
    AccountSessionState m_sessionState = AccountSessionState::SignedOut;
    QString m_sessionIdentity;
    quint64 m_sessionGeneration = 0;
    QPointer<QNetworkReply> m_activeReply;
    QList<SyncedInboxMessage> m_inboxMessages;
    QSet<QString> m_inboxPages;
    QStringList m_uploadedMutationIds;
    std::function<bool()> m_synchronizationPrerequisite;
};

#endif // USERDATASYNCRUNTIME_H
