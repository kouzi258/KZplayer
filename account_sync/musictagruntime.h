#ifndef MUSICTAGRUNTIME_H
#define MUSICTAGRUNTIME_H

#include "interface/AccountSyncTypes.h"
#include "interface/IMusicTagService.h"
#include "lan_connection/lanconnectiontypes.h"

#include <QNetworkAccessManager>
#include <QPointer>
#include <QUrl>

#include <functional>
#include <memory>

class AccountSessionRuntime;
class QJsonObject;
class QNetworkReply;

struct MusicTagRuntimeContext
{
    std::function<AccountSessionSnapshot()> account;
    std::function<LanRequestContext()> requestContext;
    std::function<QUrl()> baseUrl;
};

class MusicTagRuntime final : public QObject, public IMusicTagService
{
    Q_OBJECT
    Q_INTERFACES(IMusicTagService)

public:
    explicit MusicTagRuntime(AccountSessionRuntime* accountSession,
                             QObject* parent = nullptr);
    MusicTagRuntime(MusicTagRuntimeContext context,
                    QNetworkAccessManager* network,
                    QObject* parent = nullptr);

    MusicTagServiceSnapshot snapshot() const override;
    void searchCanonical(const QString& query) override;
    void loadUploadProposals(const QString& uploadId) override;
    void submitUploadProposal(const QString& uploadId,
                              const QString& operationId,
                              const QString& title,
                              MusicTagProminence prominence) override;
    void loadPendingProposals() override;
    void reviewProposal(const QString& proposalId,
                        const MusicTagReviewDecision& decision) override;
    void observe(QObject* context, std::function<void()> observer) override;

private:
    struct Observer
    {
        QPointer<QObject> context;
        std::function<void()> callback;
    };

    using Accept = std::function<void(const QJsonObject&)>;
    void request(const QString& path, const QJsonObject* body, Accept accept);
    void applyProposals(const QJsonObject& payload, const QString& field,
                        QList<MusicTagProposalView>* destination);
    void refreshAuthorization();
    void fail(const QString& message);
    void notifyObservers();

    MusicTagRuntimeContext m_context;
    std::unique_ptr<QNetworkAccessManager> m_ownedNetwork;
    QNetworkAccessManager* m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
    MusicTagServiceSnapshot m_snapshot;
    QString m_accountIdentity;
    quint64 m_generation = 0;
    QList<Observer> m_observers;
};

#endif // MUSICTAGRUNTIME_H
