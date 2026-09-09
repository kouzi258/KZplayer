#include "serveradministrationruntime.h"

#include "accountsessionruntime.h"
#include "interface/ILanConnectionService.h"
#include "lan_connection/pinnedrequestpolicy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include <memory>
#include <utility>

namespace
{
QUrl serverBaseUrl(ILanConnectionService* connections, const QString& serverId)
{
    if (!connections) return {};
    for (const LanServerCandidate& candidate : connections->candidates())
    {
        if (candidate.serverId != serverId) continue;
        for (const QUrl& address : candidate.addresses)
        {
            if (address.isValid() && address.scheme() == QStringLiteral("https"))
                return address;
        }
    }
    return {};
}
}

ServerAdministrationRuntime::ServerAdministrationRuntime(
    ILanConnectionService* connections,
    AccountSessionRuntime* accountSession,
    QObject* parent)
    : ServerAdministrationRuntime(
          connections, accountSession, nullptr, parent)
{
}

ServerAdministrationRuntime::ServerAdministrationRuntime(
    ILanConnectionService* connections,
    AccountSessionRuntime* accountSession,
    QNetworkAccessManager* network,
    QObject* parent)
    : QObject(parent)
    , m_connections(connections)
    , m_accountSession(accountSession)
    , m_network(network)
{
    if (!m_network)
    {
        m_ownedNetwork = std::make_unique<QNetworkAccessManager>();
        m_network = m_ownedNetwork.get();
    }
    if (m_accountSession)
    {
        m_accountSession->observe(this, [this]() {
            refreshAuthorization();
        });
    }
    refreshAuthorization();
}

ServerAdministrationSnapshot ServerAdministrationRuntime::snapshot() const
{
    return m_snapshot;
}

void ServerAdministrationRuntime::loadBootstrapStatus(const QString& serverId)
{
    const QString requested = serverId.trimmed();
    if (requested.isEmpty())
    {
        fail(QStringLiteral("请选择已配对的服务器"));
        return;
    }
    m_snapshot.serverId = requested;
    refreshAuthorization();
    request(QStringLiteral("/v1/bootstrap/status"), nullptr, false,
            [this](const QJsonObject& payload) {
        m_snapshot.statusKnown = true;
        m_snapshot.initialized = payload.value(QStringLiteral("initialized")).toBool();
        m_snapshot.statusMessage = m_snapshot.initialized
            ? QStringLiteral("服务器已初始化")
            : QStringLiteral("服务器等待创建唯一管理员");
        if (m_snapshot.initialized && m_snapshot.authorized)
        {
            request(QStringLiteral("/v1/admin/status"), nullptr, true,
                    [this](const QJsonObject& adminPayload) {
                applyAdminStatus(adminPayload);
            });
        }
    });
}

void ServerAdministrationRuntime::initializeOwner(
    const QString& serverId,
    const QString& code,
    const QString& username,
    const QString& password)
{
    m_snapshot.serverId = serverId.trimmed();
    QJsonObject body{
        {QStringLiteral("code"), code.trimmed()},
        {QStringLiteral("username"), username.trimmed()},
        {QStringLiteral("password"), password}
    };
    request(QStringLiteral("/v1/bootstrap/owner"), &body, false,
            [this](const QJsonObject&) {
        m_snapshot.statusKnown = true;
        m_snapshot.initialized = true;
        m_snapshot.statusMessage = QStringLiteral("管理员已创建，请使用该账户登录");
    });
}

void ServerAdministrationRuntime::loadUsers()
{
    request(QStringLiteral("/v1/admin/users"), nullptr, true,
            [this](const QJsonObject& payload) {
        QList<ServerAdminUser> users;
        for (const QJsonValue& value : payload.value(QStringLiteral("users")).toArray())
        {
            const QJsonObject row = value.toObject();
            ServerAdminUser user;
            user.userId = row.value(QStringLiteral("userId")).toString();
            user.username = row.value(QStringLiteral("username")).toString();
            user.displayName = row.value(QStringLiteral("displayName")).toString();
            for (const QJsonValue& role : row.value(QStringLiteral("roles")).toArray())
                user.roles.append(role.toString());
            user.disabled = row.value(QStringLiteral("disabled")).toBool();
            users.append(user);
        }
        m_snapshot.users = users;
    });
}

void ServerAdministrationRuntime::loadDevices()
{
    request(QStringLiteral("/v1/admin/devices"), nullptr, true,
            [this](const QJsonObject& payload) {
        QList<ServerAdminDevice> devices;
        for (const QJsonValue& value : payload.value(QStringLiteral("devices")).toArray())
        {
            const QJsonObject row = value.toObject();
            devices.append({row.value(QStringLiteral("deviceId")).toString(),
                            row.value(QStringLiteral("displayName")).toString(),
                            row.value(QStringLiteral("lastSeen")).toString(),
                            row.value(QStringLiteral("revoked")).toBool()});
        }
        m_snapshot.devices = devices;
    });
}

void ServerAdministrationRuntime::revokeDevice(const QString& deviceId)
{
    QJsonObject body{{QStringLiteral("deviceId"), deviceId}};
    request(QStringLiteral("/v1/admin/devices/revoke"), &body, true,
            [this](const QJsonObject&) { loadDevices(); });
}

void ServerAdministrationRuntime::setAdministrator(const QString& userId, bool enabled)
{
    QJsonObject body{{QStringLiteral("userId"), userId},
                     {QStringLiteral("enabled"), enabled}};
    request(QStringLiteral("/v1/admin/users/administrator"), &body, true,
            [this](const QJsonObject&) { loadUsers(); });
}

void ServerAdministrationRuntime::createInvitation()
{
    const QJsonObject body;
    request(QStringLiteral("/v1/admin/invitations"), &body, true,
            [this](const QJsonObject& payload) {
        m_snapshot.statusMessage = QStringLiteral("邀请码：%1")
            .arg(payload.value(QStringLiteral("code")).toString());
    });
}

void ServerAdministrationRuntime::sendInboxMessage(const AdminInboxDraft& draft)
{
    QJsonObject body{{QStringLiteral("recipientUserId"), draft.recipientUserId},
                     {QStringLiteral("subject"), draft.subject},
                     {QStringLiteral("body"), draft.body}};
    request(QStringLiteral("/v1/admin/inbox"), &body, true,
            [this](const QJsonObject&) {
        m_snapshot.statusMessage = QStringLiteral("站内信已发送");
    });
}

void ServerAdministrationRuntime::observe(
    QObject* context,
    std::function<void()> observer)
{
    if (context && observer) m_observers.append({context, std::move(observer)});
}

void ServerAdministrationRuntime::refreshAuthorization()
{
    const AccountSessionSnapshot account = m_accountSession
        ? m_accountSession->snapshot() : AccountSessionSnapshot{};
    if (m_snapshot.serverId.isEmpty() && !account.serverId.isEmpty())
        m_snapshot.serverId = account.serverId;
    const bool sameServer = !m_snapshot.serverId.isEmpty()
        && account.serverId == m_snapshot.serverId;
    m_snapshot.authorized = sameServer
        && account.state == AccountSessionState::SignedIn
        && (account.roles.contains(QStringLiteral("owner"))
            || account.roles.contains(QStringLiteral("admin")));
    notifyObservers();
}

void ServerAdministrationRuntime::request(
    const QString& path,
    const QJsonObject* body,
    bool accountRequired,
    std::function<void(const QJsonObject&)> accept)
{
    if (m_snapshot.busy)
    {
        fail(QStringLiteral("已有管理请求正在执行"));
        return;
    }
    LanRequestContext context = accountRequired && m_accountSession
        ? m_accountSession->accountRequestContext()
        : (m_connections ? m_connections->requestContext(m_snapshot.serverId)
                         : LanRequestContext{});
    const QUrl base = accountRequired && m_accountSession
        ? m_accountSession->serverBaseUrl()
        : serverBaseUrl(m_connections, m_snapshot.serverId);
    if (!context.isValid() || !base.isValid())
    {
        fail(accountRequired
            ? QStringLiteral("请先使用管理员账户登录当前服务器")
            : QStringLiteral("服务器尚未配对或证书上下文不可用"));
        return;
    }

    m_snapshot.busy = true;
    m_snapshot.errorMessage.clear();
    notifyObservers();
    QNetworkRequest networkRequest(base.resolved(QUrl(path)));
    PinnedRequestPolicy::applyHeaders(networkRequest, context);
    QNetworkReply* reply = nullptr;
    if (body)
    {
        networkRequest.setHeader(QNetworkRequest::ContentTypeHeader,
                                 QStringLiteral("application/json"));
        reply = m_network->post(networkRequest,
            QJsonDocument(*body).toJson(QJsonDocument::Compact));
    }
    else
    {
        reply = m_network->get(networkRequest);
    }
    auto rejection = std::make_shared<QString>();
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, rejection, accept = std::move(accept)]() {
        const QJsonObject envelope = QJsonDocument::fromJson(reply->readAll()).object();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        m_snapshot.busy = false;
        if (!rejection->isEmpty() || reply->error() != QNetworkReply::NoError
            || status < 200 || status >= 300)
        {
            const QString message = !rejection->isEmpty() ? *rejection
                : envelope.value(QStringLiteral("message")).toString(
                    reply->errorString());
            reply->deleteLater();
            fail(message);
            return;
        }
        const QJsonObject payload = envelope.value(QStringLiteral("payload")).toObject();
        reply->deleteLater();
        accept(payload);
        m_snapshot.errorMessage.clear();
        notifyObservers();
    });
}

void ServerAdministrationRuntime::applyAdminStatus(const QJsonObject& payload)
{
    m_snapshot.capabilities.clear();
    for (const QJsonValue& value : payload.value(QStringLiteral("capabilities")).toArray())
        m_snapshot.capabilities.append(value.toString());
    m_snapshot.statusMessage = QStringLiteral("管理员会话已连接");
}

void ServerAdministrationRuntime::fail(const QString& message)
{
    m_snapshot.busy = false;
    m_snapshot.errorMessage = message;
    notifyObservers();
}

void ServerAdministrationRuntime::notifyObservers()
{
    for (auto it = m_observers.begin(); it != m_observers.end();)
    {
        if (!it->context) it = m_observers.erase(it);
        else
        {
            it->callback();
            ++it;
        }
    }
}
