#include "accountsessionruntime.h"

#include "lan_connection/pinnedrequestpolicy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace
{
constexpr qint64 accessRefreshMarginMs = 60 * 1000;

QString responseError(const QJsonObject& object, const QString& fallback)
{
    const QString message = object.value(QStringLiteral("message")).toString().trimmed();
    return message.isEmpty() ? fallback : message;
}
}

AccountSessionRuntime::AccountSessionRuntime(
    ILanConnectionService* connections,
    std::unique_ptr<IAccountCredentialStore> credentialStore,
    QObject* parent)
    : AccountSessionRuntime(
        connections, std::move(credentialStore), nullptr, parent)
{
}

AccountSessionRuntime::AccountSessionRuntime(
    ILanConnectionService* connections,
    std::unique_ptr<IAccountCredentialStore> credentialStore,
    QNetworkAccessManager* network,
    QObject* parent)
    : QObject(parent)
    , m_connections(connections)
    , m_store(std::move(credentialStore))
    , m_network(network)
{
    if (!m_network)
    {
        m_ownedNetwork = std::make_unique<QNetworkAccessManager>();
        m_network = m_ownedNetwork.get();
    }
}

AccountSessionSnapshot AccountSessionRuntime::snapshot() const
{
    return m_snapshot;
}

void AccountSessionRuntime::login(
    const QString& serverId,
    const QString& username,
    const QString& password,
    bool remember)
{
    if (m_refreshInFlight || m_snapshot.state == AccountSessionState::Authenticating)
    {
        return;
    }
    if (!m_connections || !m_network || username.trimmed().isEmpty()
        || password.isEmpty())
    {
        fail(QStringLiteral("登录参数无效"));
        return;
    }

    const LanRequestContext context = m_connections->requestContext(serverId);
    const QUrl serverBaseUrl = baseUrl(serverId);
    if (!context.isValid() || !serverBaseUrl.isValid())
    {
        fail(QStringLiteral("服务器尚未配对或地址不可用"));
        return;
    }

    m_snapshot.serverId = serverId;
    m_snapshot.state = AccountSessionState::Authenticating;
    m_snapshot.errorMessage.clear();
    m_remember = remember;
    notifyObservers();

    QNetworkRequest request(serverBaseUrl.resolved(QUrl(QStringLiteral("/v1/session/login"))));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    PinnedRequestPolicy::applyHeaders(request, context);
    QByteArray body = QJsonDocument(QJsonObject{
        {QStringLiteral("username"), username},
        {QStringLiteral("password"), password}
    }).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = m_network->post(request, body);
    body.fill('\0');

    const auto rejection = std::make_shared<QString>();
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection]() {
        handleSessionReply(reply, false, *rejection);
    });
}

void AccountSessionRuntime::logout()
{
    const QString serverId = m_credential.serverId;
    const QUrl serverBaseUrl = baseUrl(serverId);
    LanRequestContext context = accountRequestContext();
    if (m_network && serverBaseUrl.isValid() && context.isValid())
    {
        QNetworkRequest request(serverBaseUrl.resolved(QUrl(QStringLiteral("/v1/session/logout"))));
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        PinnedRequestPolicy::applyHeaders(request, context);
        QNetworkReply* reply = m_network->post(request, QByteArrayLiteral("{}"));
        PinnedRequestPolicy::attachTlsGuard(reply, context, reply, {});
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    }

    if (m_store && !serverId.isEmpty())
    {
        m_store->remove(serverId);
    }
    clearCredential();
    m_snapshot = {};
    notifyObservers();
}

void AccountSessionRuntime::observe(QObject* context, std::function<void()> observer)
{
    if (!context || !observer)
    {
        return;
    }
    m_observers.append({context, std::move(observer)});
}

void AccountSessionRuntime::ensureAccessToken()
{
    if (m_credential.hasUsableAccessToken()
        && m_credential.accessExpiresAtMs
            > QDateTime::currentMSecsSinceEpoch() + accessRefreshMarginMs)
    {
        return;
    }
    startRefresh();
}

LanRequestContext AccountSessionRuntime::accountRequestContext() const
{
    if (!m_connections || !m_credential.hasUsableAccessToken())
    {
        return {};
    }
    LanRequestContext context = m_connections->requestContext(m_credential.serverId);
    if (!context.isValid())
    {
        return {};
    }
    context.bearerToken = m_credential.accessToken;
    return context;
}

QUrl AccountSessionRuntime::serverBaseUrl() const
{
    return baseUrl(m_credential.serverId.isEmpty()
        ? m_snapshot.serverId
        : m_credential.serverId);
}

bool AccountSessionRuntime::restore(const QString& serverId, QString* errorMessage)
{
    if (!m_store)
    {
        if (errorMessage) *errorMessage = QStringLiteral("账户凭据存储不可用");
        return false;
    }
    const auto credential = m_store->load(serverId, errorMessage);
    if (!credential.has_value())
    {
        return false;
    }
    m_credential = *credential;
    m_remember = true;
    m_snapshot.serverId = m_credential.serverId;
    m_snapshot.userId = m_credential.userId;
    m_snapshot.displayName = m_credential.displayName;
    m_snapshot.roles = m_credential.roles;
    return startRefresh();
}

QUrl AccountSessionRuntime::baseUrl(const QString& serverId) const
{
    if (!m_connections)
    {
        return {};
    }
    for (const LanServerCandidate& candidate : m_connections->candidates())
    {
        if (candidate.serverId != serverId)
        {
            continue;
        }
        for (const QUrl& address : candidate.addresses)
        {
            if (address.isValid() && address.scheme() == QStringLiteral("https"))
            {
                return address;
            }
        }
    }
    return {};
}

bool AccountSessionRuntime::startRefresh()
{
    if (m_refreshInFlight)
    {
        return true;
    }
    if (!m_connections || !m_network || !m_credential.hasRefreshCredential())
    {
        fail(QStringLiteral("没有可用的账户刷新凭据"));
        return false;
    }

    const QUrl serverBaseUrl = baseUrl(m_credential.serverId);
    LanRequestContext context = m_connections->requestContext(m_credential.serverId);
    if (!serverBaseUrl.isValid() || !context.isValid())
    {
        fail(QStringLiteral("服务器尚未配对或地址不可用"));
        return false;
    }
    context.bearerToken = m_credential.refreshToken;

    m_refreshInFlight = true;
    m_snapshot.state = AccountSessionState::Refreshing;
    m_snapshot.errorMessage.clear();
    notifyObservers();

    QNetworkRequest request(serverBaseUrl.resolved(QUrl(QStringLiteral("/v1/session/refresh"))));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    PinnedRequestPolicy::applyHeaders(request, context);
    QNetworkReply* reply = m_network->post(request, QByteArrayLiteral("{}"));
    const auto rejection = std::make_shared<QString>();
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection]() {
        handleSessionReply(reply, true, *rejection);
    });
    return true;
}

void AccountSessionRuntime::handleSessionReply(
    QNetworkReply* reply,
    bool refreshing,
    const QString& requestRejection)
{
    if (!reply)
    {
        if (refreshing) m_refreshInFlight = false;
        fail(QStringLiteral("账户请求没有返回结果"));
        return;
    }

    const QByteArray bytes = reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    const QJsonObject object = document.isObject() ? document.object() : QJsonObject{};
    const QString networkError = reply->errorString();
    const bool requestFailed = !requestRejection.isEmpty()
        || reply->error() != QNetworkReply::NoError
        || status < 200 || status >= 300;
    reply->deleteLater();
    if (refreshing) m_refreshInFlight = false;

    if (requestFailed)
    {
        fail(!requestRejection.isEmpty()
            ? requestRejection
            : responseError(object, networkError));
        return;
    }
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        fail(QStringLiteral("账户响应格式无效"));
        return;
    }

    QString errorMessage;
    if (!adoptPayload(object.value(QStringLiteral("payload")).toObject(), &errorMessage))
    {
        fail(errorMessage);
        return;
    }
    if (m_remember && m_store)
    {
        QString persistenceError;
        if (!m_store->save(m_credential, &persistenceError)
            && m_store->persistenceAvailable())
        {
            m_snapshot.errorMessage = persistenceError;
        }
    }
    notifyObservers();
}

bool AccountSessionRuntime::adoptPayload(
    const QJsonObject& payload,
    QString* errorMessage)
{
    AccountCredential credential;
    credential.serverId = m_snapshot.serverId;
    credential.userId = payload.value(QStringLiteral("userId")).toString();
    credential.username = payload.value(QStringLiteral("username")).toString();
    credential.displayName = payload.value(QStringLiteral("displayName")).toString();
    for (const QJsonValue& role : payload.value(QStringLiteral("roles")).toArray())
    {
        credential.roles.append(role.toString());
    }
    credential.accessToken = payload.value(QStringLiteral("accessToken")).toString().toUtf8();
    credential.refreshToken = payload.value(QStringLiteral("refreshToken")).toString().toUtf8();
    credential.accessExpiresAtMs = static_cast<qint64>(
        payload.value(QStringLiteral("accessExpiresAtMs")).toDouble());
    credential.refreshExpiresAtMs = static_cast<qint64>(
        payload.value(QStringLiteral("refreshExpiresAtMs")).toDouble());
    if (!credential.hasRefreshCredential() || !credential.hasUsableAccessToken())
    {
        if (errorMessage) *errorMessage = QStringLiteral("账户响应缺少有效凭据");
        return false;
    }

    clearCredential();
    m_credential = std::move(credential);
    m_snapshot.serverId = m_credential.serverId;
    m_snapshot.userId = m_credential.userId;
    m_snapshot.displayName = m_credential.displayName;
    m_snapshot.roles = m_credential.roles;
    m_snapshot.state = AccountSessionState::SignedIn;
    m_snapshot.errorMessage.clear();
    return true;
}

void AccountSessionRuntime::fail(const QString& message)
{
    m_snapshot.state = AccountSessionState::Failed;
    m_snapshot.errorMessage = message.isEmpty()
        ? QStringLiteral("账户请求失败")
        : message;
    notifyObservers();
}

void AccountSessionRuntime::notifyObservers()
{
    QList<std::function<void()>> callbacks;
    for (qsizetype index = m_observers.size(); index > 0; --index)
    {
        const qsizetype current = index - 1;
        if (m_observers.at(current).context.isNull())
        {
            m_observers.removeAt(current);
            continue;
        }
        callbacks.append(m_observers.at(current).callback);
    }
    for (const auto& callback : callbacks)
    {
        callback();
    }
}

void AccountSessionRuntime::clearCredential()
{
    m_credential.accessToken.fill('\0');
    m_credential.refreshToken.fill('\0');
    m_credential = {};
}
