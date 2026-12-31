#ifndef LANCONNECTIONSERVICE_H
#define LANCONNECTIONSERVICE_H

#include "interface/ILanConnectionService.h"
#include "lancredentialstore.h"

#include <QHash>
#include <QObject>
#include <QPointer>

#include <memory>

class LanDiscoverySource;
class ManualLanDiscoverySource;
class QNetworkAccessManager;
class QNetworkReply;

class LanConnectionService final
    : public QObject,
      public ILanConnectionService
{
    Q_OBJECT
    Q_INTERFACES(ILanConnectionService)

public:
    explicit LanConnectionService(
        std::unique_ptr<ILanCredentialStore> credentialStore,
        int protocolVersion = 1,
        QObject* parent = nullptr);
    ~LanConnectionService() override;
    int pendingOperationCount() const override;
    void cancelPendingOperations() override;

    QList<LanServerCandidate> candidates() const override;
    LanConnectionState state(const QString& serverId) const override;
    void startDiscovery() override;
    void addManualAddress(const QString& address) override;
    void connectToServer(const QString& serverId) override;
    void pair(const QString& serverId,
              const QString& code,
              bool acceptObservedFingerprint) override;
    void forget(const QString& serverId) override;
    LanRequestContext requestContext(
        const QString& serverId) const override;
    QByteArray observedFingerprint(
        const QString& serverId) const override;
    QString statusMessage(
        const QString& serverId) const override;
    void observe(
        QObject* context,
        std::function<void()> observer) override;

signals:
    void candidatesChanged();
    void connectionStateChanged(
        const QString& serverId,
        LanConnectionState state,
        const QString& message);
    void observedFingerprintChanged(
        const QString& serverId,
        const QByteArray& certificateSha256);

private:
    enum class Operation
    {
        Information,
        Pairing
    };

    struct PendingRequest
    {
        Operation operation = Operation::Information;
        QString candidateId;
        QString resolvedServerId;
        QUrl baseUrl;
        QByteArray expectedFingerprint;
        QByteArray observedFingerprint;
        QString deviceId;
        LanConnectionState previousState = LanConnectionState::Discovered;
    };

    void addDiscoverySource(LanDiscoverySource* source);
    void upsertCandidate(const LanServerCandidate& candidate);
    void setState(const QString& serverId,
                  LanConnectionState state,
                  const QString& message = {});
    bool hasPendingRequest(const QString& serverId) const;
    void trackRequest(QNetworkReply* reply, const PendingRequest& pending);
    void discardRequests(const QString& serverId);
    void guardTls(QNetworkReply* reply);
    void finishRequest(QNetworkReply* reply);
    QUrl endpoint(const QUrl& base, const QString& path) const;

    std::unique_ptr<ILanCredentialStore> m_credentialStore;
    int m_protocolVersion = 1;
    QNetworkAccessManager* m_network = nullptr;
    ManualLanDiscoverySource* m_manual = nullptr;
    QList<LanDiscoverySource*> m_discoverySources;
    QHash<QString, LanServerCandidate> m_candidates;
    QHash<QString, LanServerCredential> m_credentials;
    QHash<QString, LanConnectionState> m_states;
    QHash<QString, QString> m_statusMessages;
    QHash<QString, QByteArray> m_observedFingerprints;
    QHash<QNetworkReply*, PendingRequest> m_pending;
};

class DisabledLanConnectionService final
    : public QObject,
      public ILanConnectionService
{
    Q_OBJECT
    Q_INTERFACES(ILanConnectionService)

public:
    explicit DisabledLanConnectionService(QObject* parent = nullptr);
    int pendingOperationCount() const override { return 0; }
    QList<LanServerCandidate> candidates() const override;
    LanConnectionState state(const QString& serverId) const override;
    void startDiscovery() override;
    void addManualAddress(const QString& address) override;
    void connectToServer(const QString& serverId) override;
    void pair(const QString& serverId,
              const QString& code,
              bool acceptObservedFingerprint) override;
    void forget(const QString& serverId) override;
    LanRequestContext requestContext(const QString& serverId) const override;
    QByteArray observedFingerprint(const QString& serverId) const override;
    QString statusMessage(const QString& serverId) const override;
    void observe(QObject* context,
                 std::function<void()> observer) override;
};

#endif // LANCONNECTIONSERVICE_H
