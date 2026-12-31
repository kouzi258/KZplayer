#include "lanconnectionservice.h"

#include "landiscoverysource.h"
#include "interface/LanServerAddress.h"
#include "manualdiscoverysource.h"
#include "windowsdnssdsource.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslSocket>
#include <QSysInfo>
#include <QUuid>

namespace
{
QByteArray peerDigest(QNetworkReply* reply)
{
    return reply->sslConfiguration()
        .peerCertificate()
        .digest(QCryptographicHash::Sha256);
}

bool sameDigest(const QByteArray& left,
                const QByteArray& right)
{
    if (left.size() != right.size() || left.isEmpty())
    {
        return false;
    }
    unsigned char difference = 0;
    for (qsizetype index = 0; index < left.size(); ++index)
    {
        difference |= static_cast<unsigned char>(left.at(index))
                      ^ static_cast<unsigned char>(right.at(index));
    }
    return difference == 0;
}
}

LanConnectionService::LanConnectionService(
    std::unique_ptr<ILanCredentialStore> credentialStore,
    int protocolVersion,
    QObject* parent)
    : QObject(parent)
    , m_credentialStore(std::move(credentialStore))
    , m_protocolVersion(qMax(1, protocolVersion))
    , m_network(new QNetworkAccessManager(this))
    , m_manual(new ManualLanDiscoverySource(this))
{
    m_network->setTransferTimeout(15000);
    qRegisterMetaType<LanConnectionState>();
    qRegisterMetaType<LanServerCandidate>();
    addDiscoverySource(m_manual);
    addDiscoverySource(new WindowsDnsSdSource(this));

    if (m_credentialStore)
    {
        QString error;
        const QList<LanServerCredential> credentials =
            m_credentialStore->loadAll(&error);
        for (const LanServerCredential& credential : credentials)
        {
            m_credentials.insert(credential.serverId, credential);
            LanServerCandidate candidate;
            candidate.serverId = credential.serverId;
            candidate.displayName = credential.baseUrl.host();
            candidate.addresses = {credential.baseUrl};
            candidate.protocolVersion = m_protocolVersion;
            candidate.expiresAtUtc = QDateTime::currentDateTimeUtc().addYears(10);
            m_candidates.insert(candidate.serverId, candidate);
            m_states.insert(candidate.serverId, LanConnectionState::Offline);
        }
    }
}

LanConnectionService::~LanConnectionService()
{
    for (LanDiscoverySource* source : m_discoverySources)
    {
        source->stop();
    }
    const QList<QNetworkReply*> replies = m_pending.keys();
    for (QNetworkReply* reply : replies)
    {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

QList<LanServerCandidate> LanConnectionService::candidates() const
{
    return m_candidates.values();
}

LanConnectionState LanConnectionService::state(
    const QString& serverId) const
{
    return m_states.value(serverId, LanConnectionState::Discovered);
}

void LanConnectionService::addDiscoverySource(
    LanDiscoverySource* source)
{
    m_discoverySources.append(source);
    connect(source, &LanDiscoverySource::candidateUpserted,
            this, &LanConnectionService::upsertCandidate);
    connect(source, &LanDiscoverySource::candidateRemoved,
            this, [this](const QString& serverId) {
        if (!m_credentials.contains(serverId))
        {
            discardRequests(serverId);
            m_observedFingerprints.remove(serverId);
            m_statusMessages.remove(serverId);
            m_candidates.remove(serverId);
            m_states.remove(serverId);
            emit candidatesChanged();
        }
    });
}

void LanConnectionService::startDiscovery()
{
    for (LanDiscoverySource* source : m_discoverySources)
    {
        source->start();
    }
}

int LanConnectionService::pendingOperationCount() const
{
    return m_pending.size();
}

void LanConnectionService::cancelPendingOperations()
{
    QList<QPointer<QNetworkReply>> replies;
    for (auto* reply : m_pending.keys()) replies.append(reply);
    for (const auto& reply : replies) {
        if (reply && m_pending.contains(reply.data())) {
            reply->setProperty("qtmusicControlCancelled", true);
            reply->abort();
        }
    }
}

void LanConnectionService::addManualAddress(
    const QString& address)
{
    // A manual candidate gets its permanent ID after /connection/info.
    // Re-entering the same endpoint must not recreate the temporary ID.
    const QUrl url = ManualLanDiscoverySource::normalizeAddress(address);
    for (auto it = m_candidates.cbegin(); it != m_candidates.cend(); ++it)
    {
        if (!it->addresses.isEmpty() && matchesLanServerAddress(it->addresses.first(), url))
            return;
    }
    m_manual->addAddress(address);
}

void LanConnectionService::upsertCandidate(
    const LanServerCandidate& candidate)
{
    if (!candidate.isValid())
    {
        return;
    }
    LanServerCandidate merged = m_candidates.value(candidate.serverId);
    if (merged.serverId.isEmpty())
    {
        merged = candidate;
    }
    else
    {
        merged.displayName = candidate.displayName;
        merged.protocolVersion = candidate.protocolVersion;
        merged.tlsRequired = candidate.tlsRequired;
        merged.expiresAtUtc = candidate.expiresAtUtc;
        for (const QUrl& address : candidate.addresses)
        {
            if (!merged.addresses.contains(address))
            {
                merged.addresses.append(address);
            }
        }
    }
    m_candidates.insert(candidate.serverId, merged);
    emit candidatesChanged();
}

QUrl LanConnectionService::endpoint(
    const QUrl& base,
    const QString& path) const
{
    QUrl normalized = base;
    normalized.setPath(QStringLiteral("/"));
    return normalized.resolved(QUrl(path));
}

void LanConnectionService::connectToServer(
    const QString& serverId)
{
    if (hasPendingRequest(serverId)) return;
    const LanServerCandidate candidate = m_candidates.value(serverId);
    if (!candidate.isValid())
    {
        setState(serverId, LanConnectionState::ServerUnavailable,
                 tr("服务器地址不可用"));
        return;
    }
    const QUrl base = candidate.addresses.first();
    QNetworkRequest request(
        endpoint(base, QStringLiteral("/connection/info")));
    QSslConfiguration ssl = request.sslConfiguration();
    ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
    request.setSslConfiguration(ssl);
    QNetworkReply* reply = m_network->get(request);
    PendingRequest pending;
    pending.operation = Operation::Information;
    pending.previousState = state(serverId);
    pending.candidateId = serverId;
    pending.baseUrl = base;
    if (m_credentials.contains(serverId))
    {
        pending.expectedFingerprint =
            m_credentials.value(serverId).certificateSha256;
    }
    trackRequest(reply, pending);
}

bool LanConnectionService::hasPendingRequest(const QString& serverId) const
{
    for (const auto& pending : m_pending)
        if (pending.candidateId == serverId) return true;
    return false;
}

void LanConnectionService::trackRequest(
    QNetworkReply* reply, const PendingRequest& pending)
{
    m_pending.insert(reply, pending);
    guardTls(reply);
    connect(reply, &QNetworkReply::finished,
            this, [this, reply]() { finishRequest(reply); });
    // Observers can cancel synchronously when the state changes.
    setState(pending.candidateId, LanConnectionState::Connecting);
}

void LanConnectionService::discardRequests(const QString& serverId)
{
    for (auto* reply : m_pending.keys())
    {
        const auto it = m_pending.constFind(reply);
        if (it == m_pending.cend() || it->candidateId != serverId) continue;
        m_pending.remove(reply);
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void LanConnectionService::guardTls(QNetworkReply* reply)
{
    const auto verify = [this, reply](bool ignoreErrors) {
        auto found = m_pending.find(reply);
        if (found == m_pending.end())
        {
            reply->abort();
            return;
        }
        const QByteArray digest = peerDigest(reply);
        if (found->expectedFingerprint.isEmpty())
        {
            found->observedFingerprint = digest;
            if (ignoreErrors)
            {
                reply->ignoreSslErrors();
            }
            return;
        }
        if (sameDigest(found->expectedFingerprint, digest))
        {
            found->observedFingerprint = digest;
            if (ignoreErrors)
            {
                reply->ignoreSslErrors();
            }
            return;
        }
        const QString serverId = found->candidateId;
        setState(serverId,
                 LanConnectionState::CertificateMismatch,
                 tr("服务器证书与已固定指纹不一致"));
        reply->abort();
    };
    connect(reply, &QNetworkReply::sslErrors,
            this, [verify](const QList<QSslError>&) {
        verify(true);
    });
    connect(reply, &QNetworkReply::encrypted,
            this, [verify]() {
        verify(false);
    });
}

void LanConnectionService::finishRequest(QNetworkReply* reply)
{
    if (!m_pending.contains(reply)) return;
    const PendingRequest pending = m_pending.take(reply);
    if (reply->property("qtmusicControlCancelled").toBool()) {
        reply->deleteLater();
        setState(pending.candidateId, pending.previousState, tr("Request cancelled."));
        return;
    }
    const int status = reply->attribute(
        QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QByteArray body = networkError == QNetworkReply::NoError ? reply->readAll() : QByteArray{};
    reply->deleteLater();
    if (networkError != QNetworkReply::NoError || status < 200 || status >= 300)
    {
        if (state(pending.candidateId) != LanConnectionState::CertificateMismatch)
        {
            setState(pending.candidateId,
                     pending.operation == Operation::Pairing && status == 409
                         ? LanConnectionState::PairingCodeRejected
                         : LanConnectionState::ServerUnavailable,
                     tr("局域网服务器请求失败"));
        }
        return;
    }
    const QJsonObject envelope = QJsonDocument::fromJson(body).object();
    const QJsonObject payload = envelope.value(QStringLiteral("payload")).toObject();
    if (pending.operation == Operation::Information)
    {
        const QString resolvedId = payload.value(QStringLiteral("serverId")).toString();
        const int protocol = payload.value(QStringLiteral("protocolVersion")).toInt();
        if (resolvedId.isEmpty() || protocol != m_protocolVersion)
        {
            setState(pending.candidateId,
                     LanConnectionState::ProtocolMismatch,
                     tr("局域网协议版本不兼容"));
            return;
        }
        LanServerCandidate candidate = m_candidates.take(pending.candidateId);
        candidate.serverId = resolvedId;
        candidate.displayName = payload.value(QStringLiteral("displayName")).toString();
        candidate.protocolVersion = protocol;
        m_candidates.insert(resolvedId, candidate);
        m_states.remove(pending.candidateId);
        if (!pending.observedFingerprint.isEmpty())
        {
            m_observedFingerprints.insert(resolvedId, pending.observedFingerprint);
            emit observedFingerprintChanged(resolvedId,
                                             pending.observedFingerprint);
        }
        const bool paired = m_credentials.contains(resolvedId);
        setState(resolvedId,
                 paired ? LanConnectionState::Online
                        : LanConnectionState::PairingRequired);
        emit candidatesChanged();
        return;
    }

    const QString token = payload.value(QStringLiteral("token")).toString();
    if (token.isEmpty())
    {
        setState(pending.resolvedServerId,
                 LanConnectionState::PairingCodeRejected,
                 tr("服务器未返回设备令牌"));
        return;
    }
    LanServerCredential credential;
    credential.serverId = pending.resolvedServerId;
    credential.baseUrl = pending.baseUrl;
    credential.certificateSha256 = pending.expectedFingerprint;
    credential.deviceId = pending.deviceId;
    credential.bearerToken = token.toUtf8();
    QString error;
    if (!credential.isValid()
        || !m_credentialStore
        || !m_credentialStore->save(credential, &error))
    {
        credential.bearerToken.fill('\0');
        setState(pending.resolvedServerId,
                 LanConnectionState::ServerUnavailable,
                 error.isEmpty() ? tr("无法保存设备凭据") : error);
        return;
    }
    m_credentials.insert(credential.serverId, credential);
    setState(credential.serverId, LanConnectionState::Online);
}

void LanConnectionService::pair(
    const QString& serverId,
    const QString& code,
    bool acceptObservedFingerprint)
{
    const LanServerCandidate candidate = m_candidates.value(serverId);
    if (hasPendingRequest(serverId)) return;
    const QByteArray fingerprint = m_observedFingerprints.value(serverId);
    if (!acceptObservedFingerprint
        || !candidate.isValid()
        || fingerprint.size() != 32
        || code.size() != 6)
    {
        setState(serverId, LanConnectionState::PairingCodeRejected,
                 tr("请确认服务器指纹并输入六位配对码"));
        return;
    }
    const QString deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QJsonObject payload{
        {QStringLiteral("code"), code},
        {QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("displayName"),
         QSysInfo::machineHostName().isEmpty()
             ? QCoreApplication::applicationName()
             : QSysInfo::machineHostName()},
        {QStringLiteral("protocolVersion"), m_protocolVersion}};
    QNetworkRequest request(endpoint(
        candidate.addresses.first(),
        QStringLiteral("/connection/pair")));
    QSslConfiguration ssl = request.sslConfiguration();
    ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
    request.setSslConfiguration(ssl);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));
    QNetworkReply* reply = m_network->post(
        request, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    PendingRequest pending;
    pending.operation = Operation::Pairing;
    pending.previousState = state(serverId);
    pending.candidateId = serverId;
    pending.resolvedServerId = serverId;
    pending.baseUrl = candidate.addresses.first();
    pending.expectedFingerprint = fingerprint;
    pending.deviceId = deviceId;
    trackRequest(reply, pending);
}

void LanConnectionService::forget(const QString& serverId)
{
    discardRequests(serverId);
    m_statusMessages.remove(serverId);
    if (m_credentialStore)
    {
        m_credentialStore->remove(serverId);
    }
    LanServerCredential credential = m_credentials.take(serverId);
    credential.bearerToken.fill('\0');
    m_observedFingerprints.remove(serverId);
    m_states.insert(serverId, LanConnectionState::Discovered);
    emit candidatesChanged();
}

LanRequestContext LanConnectionService::requestContext(
    const QString& serverId) const
{
    if (state(serverId) != LanConnectionState::Online)
    {
        return {};
    }
    const LanServerCredential credential = m_credentials.value(serverId);
    return {credential.serverId,
            credential.bearerToken,
            credential.certificateSha256};
}

QByteArray LanConnectionService::observedFingerprint(
    const QString& serverId) const
{
    return m_observedFingerprints.value(serverId);
}

QString LanConnectionService::statusMessage(
    const QString& serverId) const
{
    return m_statusMessages.value(serverId);
}

void LanConnectionService::observe(
    QObject* context,
    std::function<void()> observer)
{
    if (!context || !observer)
    {
        return;
    }
    connect(this, &LanConnectionService::candidatesChanged,
            context, observer);
    connect(this, &LanConnectionService::connectionStateChanged,
            context,
            [observer](const QString&, LanConnectionState, const QString&) {
        observer();
    });
    connect(this, &LanConnectionService::observedFingerprintChanged,
            context,
            [observer](const QString&, const QByteArray&) {
        observer();
    });
}

void LanConnectionService::setState(
    const QString& serverId,
    LanConnectionState value,
    const QString& message)
{
    m_states.insert(serverId, value);
    m_statusMessages.insert(serverId, message);
    emit connectionStateChanged(serverId, value, message);
}

DisabledLanConnectionService::DisabledLanConnectionService(
    QObject* parent)
    : QObject(parent)
{
}

QList<LanServerCandidate> DisabledLanConnectionService::candidates() const
{
    return {};
}

LanConnectionState DisabledLanConnectionService::state(const QString&) const
{
    return LanConnectionState::Disabled;
}

void DisabledLanConnectionService::startDiscovery() {}
void DisabledLanConnectionService::addManualAddress(const QString&) {}
void DisabledLanConnectionService::connectToServer(const QString&) {}
void DisabledLanConnectionService::pair(const QString&, const QString&, bool) {}
void DisabledLanConnectionService::forget(const QString&) {}

LanRequestContext DisabledLanConnectionService::requestContext(
    const QString&) const
{
    return {};
}

QByteArray DisabledLanConnectionService::observedFingerprint(
    const QString&) const
{
    return {};
}

QString DisabledLanConnectionService::statusMessage(
    const QString&) const
{
    return QStringLiteral("局域网功能已禁用");
}

void DisabledLanConnectionService::observe(
    QObject*, std::function<void()>)
{
}
