#ifndef USERDATASYNCRUNTIME_H
#define USERDATASYNCRUNTIME_H

#include "interface/IUserDataSyncService.h"

#include <QNetworkAccessManager>
#include <QPointer>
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
    int unreadInboxCount() const override;
    bool markInboxRead(
        const QString& messageId,
        QString* errorMessage = nullptr) override;
    bool archiveInboxMessage(
        const QString& messageId,
        QString* errorMessage = nullptr) override;
    void observe(QObject* context, std::function<void()> observer) override;

private:
    struct Observer
    {
        QPointer<QObject> context;
        std::function<void()> callback;
    };

    void uploadPending();
    void pullChanges();
    void requestBootstrap();
    void requestInbox();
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
};

#endif // USERDATASYNCRUNTIME_H
