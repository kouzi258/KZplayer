#include "accountsessionruntime.h"

#include "lan_connection/pinnedrequestpolicy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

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
    if (m_connections)
    {
        m_connections->observe(this, [this]() {
            if (m_sessionDeviceContext.isValid())
            {
                const LanRequestContext current = m_connections->requestContext(
                    m_sessionDeviceContext.serverId);
                if (current.isValid()
                    && (current.serverId != m_sessionDeviceContext.serverId
                        || current.bearerToken != m_sessionDeviceContext.bearerToken
                        || current.certificateSha256 != m_sessionDeviceContext.certificateSha256))
                {
                    cancelPendingRequest();
                    fail(QStringLiteral("服务器配对身份已变化，请重新登录"), true);
                    return;
                }
            }
            tryAutomaticRestore();
        });
        QTimer::singleShot(0, this, [this]() { tryAutomaticRestore(); });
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
    authenticate(serverId, username, password, remember, false);
}

bool AccountSessionRuntime::canRegister(const QString& serverId) const
{
    if (!m_connections || !m_snapshot.userId.isEmpty()
        || m_snapshot.state == AccountSessionState::Authenticating
        || m_snapshot.state == AccountSessionState::Refreshing) return false;
    const LanRequestContext context = m_connections->requestContext(serverId);
    const QUrl url = baseUrl(serverId);
    return context.isValid() && context.serverId == serverId
        && url.isValid() && url.scheme() == QStringLiteral("https");
}

void AccountSessionRuntime::registerAccount(
    const QString& serverId, const QString& username, const QString& displayName,
    const QString& password, bool remember)
{
    if (!m_snapshot.userId.isEmpty()
        || m_snapshot.state == AccountSessionState::Authenticating
        || m_snapshot.state == AccountSessionState::Refreshing) return;
    if (!canRegister(serverId))
    {
        fail(QStringLiteral("请先绑定并连接服务器，再注册账户"));
        return;
    }
    if (username.trimmed().size() < 3 || username.trimmed().size() > 128
        || password.size() < 10 || password.size() > 1024
        || displayName.trimmed().size() > 128)
    {
        fail(QStringLiteral("用户名需为 3–128 个字符，密码需为 10–1024 个字符，显示名称最多 128 个字符"));
        return;
    }
    authenticate(serverId, username.trimmed(), password, remember, true, displayName.trimmed());
}

void AccountSessionRuntime::authenticate(
    const QString& serverId, const QString& username, const QString& password,
    bool remember, bool registering, const QString& displayName)
{
    m_automaticRestoreAllowed = false;
    cancelPendingRequest();
    clearCredential();
    m_snapshot = {};
    m_snapshot.serverId = serverId;
    m_remember = remember;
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

    // A new login replaces the remembered identity, including an unchecked
    // "remember me" login and a failed attempt to switch users.
    if (m_store) m_store->remove(serverId);
    m_snapshot.state = AccountSessionState::Authenticating;
    m_snapshot.errorMessage.clear();
    const quint64 generation = m_generation;
    notifyObservers();
    if (generation != m_generation) return;

    QNetworkRequest request(serverBaseUrl.resolved(QUrl(registering
        ? QStringLiteral("/v1/session/register") : QStringLiteral("/v1/session/login"))));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(30000);
    PinnedRequestPolicy::applyHeaders(request, context);
    QJsonObject payload{
        {QStringLiteral("username"), username},
        {QStringLiteral("password"), password}
    };
    if (registering && !displayName.isEmpty()) payload.insert(QStringLiteral("displayName"), displayName);
    QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = m_network->post(request, body);
    m_pendingReply = reply;
    body.fill('\0');

    const auto rejection = std::make_shared<QString>();
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection, generation, context, registering]() {
        handleSessionReply(reply, false, generation, context, *rejection, registering);
    });
}

void AccountSessionRuntime::logout()
{
    m_automaticRestoreAllowed = false;
    const QString serverId = m_credential.serverId.isEmpty()
        ? m_snapshot.serverId : m_credential.serverId;
    const QUrl serverBaseUrl = baseUrl(serverId);
    LanRequestContext context = accountRequestContext();
    cancelPendingRequest();
    if (m_network && serverBaseUrl.isValid() && context.isValid())
    {
        QNetworkRequest request(serverBaseUrl.resolved(QUrl(QStringLiteral("/v1/session/logout"))));
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        request.setTransferTimeout(30000);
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
    m_remember = false;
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

void AccountSessionRuntime::ensureAccessToken(bool forceRefresh)
{
    if (m_snapshot.state == AccountSessionState::Authenticating
        || m_snapshot.state == AccountSessionState::SignedOut)
    {
        return;
    }
    if (!forceRefresh && m_credential.hasUsableAccessToken()
        && m_snapshot.state == AccountSessionState::SignedIn
        && m_credential.accessExpiresAtMs
            > QDateTime::currentMSecsSinceEpoch() + accessRefreshMarginMs)
    {
        return;
    }
    startRefresh();
}

LanRequestContext AccountSessionRuntime::accountRequestContext() const
{
    if (!m_connections || !m_credential.hasUsableAccessToken()
        || (m_snapshot.state != AccountSessionState::SignedIn
            && m_snapshot.state != AccountSessionState::Refreshing))
    {
        return {};
    }
    LanRequestContext context = m_connections->requestContext(m_credential.serverId);
    if (!context.isValid() || context.serverId != m_sessionDeviceContext.serverId
        || context.bearerToken != m_sessionDeviceContext.bearerToken
        || context.certificateSha256 != m_sessionDeviceContext.certificateSha256)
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
    if (m_refreshInFlight || m_snapshot.state == AccountSessionState::Authenticating
        || m_snapshot.state == AccountSessionState::SignedIn)
    {
        if (errorMessage) *errorMessage = QStringLiteral("已有账户会话正在使用");
        return false;
    }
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
    m_automaticRestoreAllowed = false;
    if (credential->serverId != serverId || !credential->hasRefreshCredential())
    {
        m_store->remove(serverId);
        if (errorMessage) *errorMessage = QStringLiteral("保存的账户凭据无效或已过期");
        return false;
    }
    cancelPendingRequest();
    clearCredential();
    m_snapshot = {};
    m_credential = *credential;
    m_remember = true;
    m_snapshot.serverId = m_credential.serverId;
    m_snapshot.userId = m_credential.userId;
    m_snapshot.displayName = m_credential.displayName;
    m_snapshot.roles = m_credential.roles;
    return startRefresh();
}

void AccountSessionRuntime::tryAutomaticRestore()
{
    if (!m_automaticRestoreAllowed || !m_connections || !m_store
        || m_snapshot.state != AccountSessionState::SignedOut)
    {
        return;
    }
    QSet<QString> available;
    for (const LanServerCandidate& candidate : m_connections->candidates())
    {
        if (m_connections->requestContext(candidate.serverId).isValid()
            && baseUrl(candidate.serverId).isValid())
        {
            available.insert(candidate.serverId);
        }
    }
    if (available.size() != 1) return;
    const QString serverId = *available.constBegin();
    if (m_restoreAttempts.contains(serverId)) return;
    m_restoreAttempts.insert(serverId);
    restore(serverId);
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
            if (address.isValid() && !address.host().isEmpty()
                && address.userInfo().isEmpty()
                && address.scheme() == QStringLiteral("https"))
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
        fail(QStringLiteral("账户登录已过期，请重新登录"), true);
        return false;
    }

    const QUrl serverBaseUrl = baseUrl(m_credential.serverId);
    LanRequestContext context = m_connections->requestContext(m_credential.serverId);
    if (!serverBaseUrl.isValid() || !context.isValid())
    {
        fail(QStringLiteral("服务器尚未配对或地址不可用"));
        return false;
    }
    const LanRequestContext deviceContext = context;
    context.bearerToken = m_credential.refreshToken;

    m_refreshInFlight = true;
    m_snapshot.state = AccountSessionState::Refreshing;
    m_snapshot.errorMessage.clear();
    const quint64 generation = m_generation;
    notifyObservers();
    if (generation != m_generation) return false;

    QNetworkRequest request(serverBaseUrl.resolved(QUrl(QStringLiteral("/v1/session/refresh"))));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(30000);
    PinnedRequestPolicy::applyHeaders(request, context);
    QNetworkReply* reply = m_network->post(request, QByteArrayLiteral("{}"));
    m_pendingReply = reply;
    const auto rejection = std::make_shared<QString>();
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection, generation, deviceContext]() {
        handleSessionReply(reply, true, generation, deviceContext, *rejection);
    });
    return true;
}

void AccountSessionRuntime::handleSessionReply(
    QNetworkReply* reply,
    bool refreshing,
    quint64 generation,
    const LanRequestContext& deviceContext,
    const QString& requestRejection,
    bool registering)
{
    if (generation != m_generation)
    {
        if (reply) reply->deleteLater();
        return;
    }
    m_pendingReply.clear();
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

    const LanRequestContext currentContext = m_connections
        ? m_connections->requestContext(deviceContext.serverId) : LanRequestContext{};
    if (!currentContext.isValid())
    {
        fail(QStringLiteral("服务器连接已断开，请重新连接后重试"));
        return;
    }
    if (currentContext.serverId != deviceContext.serverId
        || currentContext.bearerToken != deviceContext.bearerToken
        || currentContext.certificateSha256 != deviceContext.certificateSha256)
    {
        fail(QStringLiteral("服务器配对身份已变化，请重新登录"), true);
        return;
    }

    if (requestFailed)
    {
        QString message = responseError(object, networkError);
        if (registering && status == 409)
            message = QStringLiteral("该用户名已存在，请返回登录或更换用户名");
        else if (registering && status == 404)
            message = QStringLiteral("服务器尚未开放注册，请更新服务端或联系管理员");
        else if (registering && (status == 401 || status == 403))
            message = QStringLiteral("服务器绑定已失效，请重新绑定后注册");
        else if (registering && status == 429)
            message = QStringLiteral("注册请求过于频繁，请稍后重试");
        fail(!requestRejection.isEmpty()
            ? requestRejection
            : message,
            !requestRejection.isEmpty() || status == 401 || status == 403);
        return;
    }
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        fail(QStringLiteral("账户响应格式无效"), true);
        return;
    }

    QString errorMessage;
    if (!adoptPayload(object.value(QStringLiteral("payload")).toObject(), &errorMessage))
    {
        fail(errorMessage, true);
        return;
    }
    m_sessionDeviceContext = deviceContext;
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
    if (!m_credential.userId.isEmpty() && credential.userId != m_credential.userId)
    {
        if (errorMessage) *errorMessage = QStringLiteral("账户刷新返回了不同的用户身份");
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

void AccountSessionRuntime::fail(const QString& message, bool discardCredential)
{
    if (discardCredential)
    {
        if (m_store && !m_snapshot.serverId.isEmpty())
        {
            m_store->remove(m_snapshot.serverId);
        }
        clearCredential();
        m_snapshot.userId.clear();
        m_snapshot.displayName.clear();
        m_snapshot.roles.clear();
    }
    m_snapshot.state = AccountSessionState::Failed;
    m_snapshot.errorMessage = message.isEmpty()
        ? QStringLiteral("账户请求失败")
        : message;
    notifyObservers();
}

void AccountSessionRuntime::cancelPendingRequest()
{
    ++m_generation;
    m_refreshInFlight = false;
    const QPointer<QNetworkReply> reply = m_pendingReply;
    m_pendingReply.clear();
    if (reply)
    {
        reply->abort();
        reply->deleteLater();
    }
}

void AccountSessionRuntime::notifyObservers()
{
    QList<Observer> callbacks;
    for (qsizetype index = m_observers.size(); index > 0; --index)
    {
        const qsizetype current = index - 1;
        if (m_observers.at(current).context.isNull())
        {
            m_observers.removeAt(current);
            continue;
        }
        callbacks.append(m_observers.at(current));
    }
    for (const auto& callback : callbacks)
    {
        if (callback.context) callback.callback();
    }
}

void AccountSessionRuntime::clearCredential()
{
    m_credential.accessToken.fill('\0');
    m_credential.refreshToken.fill('\0');
    m_credential = {};
    m_sessionDeviceContext.bearerToken.fill('\0');
    m_sessionDeviceContext = {};
}
