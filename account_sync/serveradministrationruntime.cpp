#include "serveradministrationruntime.h"

#include "accountsessionruntime.h"
#include "interface/HostMediaTrack.h"
#include "interface/IHostMediaActions.h"
#include "interface/ILanConnectionService.h"
#include "lan_connection/pinnedrequestpolicy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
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
    if (m_snapshot.authorized)
    {
        request(QStringLiteral("/v1/admin/status"), nullptr, true,
                [this](const QJsonObject& payload) { applyAdminStatus(payload); });
        return;
    }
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

void ServerAdministrationRuntime::createUser(
    const QString& username,
    const QString& displayName,
    const QString& password)
{
    if (username.trimmed().size() < 3 || username.trimmed().size() > 128
        || password.size() < 10 || password.size() > 1024
        || displayName.trimmed().size() > 128)
    {
        fail(QStringLiteral("用户名需为 3–128 个字符，密码需为 10–1024 个字符，显示名称最多 128 个字符"));
        return;
    }
    QJsonObject body{{QStringLiteral("username"), username.trimmed()},
                     {QStringLiteral("password"), password}};
    if (!displayName.trimmed().isEmpty())
    {
        body.insert(QStringLiteral("displayName"), displayName.trimmed());
    }
    request(QStringLiteral("/v1/admin/users"), &body, true,
            [this](const QJsonObject&) {
        m_snapshot.statusMessage = QStringLiteral("普通用户已创建");
        loadUsers();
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
    QJsonObject body{{QStringLiteral("userId"), draft.recipientUserId},
                     {QStringLiteral("subject"), draft.subject},
                     {QStringLiteral("body"), draft.body}};
    request(QStringLiteral("/v1/admin/inbox"), &body, true,
            [this](const QJsonObject&) {
        m_snapshot.statusMessage = QStringLiteral("站内信已发送");
    });
}

void ServerAdministrationRuntime::loadPendingUploads()
{
    request(QStringLiteral("/v1/admin/uploads?limit=100&offset=0"),
            nullptr, true,
            [this](const QJsonObject& payload) { applyUploads(payload); });
}

void ServerAdministrationRuntime::previewUpload(const QString& uploadId)
{
    const QString normalized = uploadId.trimmed();
    if (normalized.isEmpty())
    {
        fail(QStringLiteral("请选择待审核音乐"));
        return;
    }
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(normalized));
    const QJsonObject body;
    request(QStringLiteral("/v1/admin/uploads/%1/preview-grant").arg(encoded),
            &body, true,
            [this, normalized, encoded](const QJsonObject& payload) {
        if (!m_mediaActions || !m_accountSession)
        {
            fail(QStringLiteral("宿主播放器不可用"));
            return;
        }
        QUrl preview = m_accountSession->serverBaseUrl().resolved(
            QUrl(QStringLiteral("/v1/admin/uploads/%1/preview").arg(encoded)));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("grant"),
                           payload.value(QStringLiteral("grant")).toString());
        preview.setQuery(query);
        const auto it = std::find_if(
            m_snapshot.uploads.cbegin(), m_snapshot.uploads.cend(),
            [&normalized](const ServerAdminUpload& upload) {
                return upload.uploadId == normalized;
            });
        HostMediaTrack track;
        track.mediaId = QStringLiteral("upload-preview:%1").arg(normalized);
        track.title = it == m_snapshot.uploads.cend()
            ? QStringLiteral("待审核音乐") : it->originalName;
        track.artist = it == m_snapshot.uploads.cend() ? QString() : it->uploader;
        track.streamUrl = preview;
        track.requestContextId = m_accountSession->snapshot().serverId;
        track.quality = QStringLiteral("preview");
        QString error;
        if (!m_mediaActions->playQueue({track}, 0, &error))
        {
            fail(error.isEmpty() ? QStringLiteral("无法播放待审核音乐") : error);
            return;
        }
        m_snapshot.statusMessage = QStringLiteral("正在试听：%1").arg(track.title);
    });
}

void ServerAdministrationRuntime::approveUpload(
    const QString& uploadId,
    const QString& operationId)
{
    QJsonObject body{{QStringLiteral("operationId"), operationId}};
    const QString encoded = QString::fromLatin1(
        QUrl::toPercentEncoding(uploadId.trimmed()));
    request(QStringLiteral("/v1/admin/uploads/%1/approve").arg(encoded),
            &body, true,
            [this](const QJsonObject& payload) { completeUploadCommand(payload); });
}

void ServerAdministrationRuntime::rejectUpload(
    const QString& uploadId,
    const QString& operationId,
    const QString& reason)
{
    QJsonObject body{{QStringLiteral("operationId"), operationId},
                     {QStringLiteral("reason"), reason.trimmed()}};
    const QString encoded = QString::fromLatin1(
        QUrl::toPercentEncoding(uploadId.trimmed()));
    request(QStringLiteral("/v1/admin/uploads/%1/reject").arg(encoded),
            &body, true,
            [this](const QJsonObject& payload) { completeUploadCommand(payload); });
}

void ServerAdministrationRuntime::retryUpload(
    const QString& uploadId,
    const QString& operationId,
    const QString& reason)
{
    QJsonObject body{{QStringLiteral("operationId"), operationId},
                     {QStringLiteral("reason"), reason.trimmed()}};
    const QString encoded = QString::fromLatin1(
        QUrl::toPercentEncoding(uploadId.trimmed()));
    request(QStringLiteral("/v1/admin/uploads/%1/retry").arg(encoded),
            &body, true,
            [this](const QJsonObject& payload) { completeUploadCommand(payload); });
}

void ServerAdministrationRuntime::setMediaActions(IHostMediaActions* mediaActions)
{
    m_mediaActions = mediaActions;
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
    const QString identity = account.serverId + QLatin1Char('\n') + account.userId;
    const bool identityChanged = identity != m_accountIdentity;
    const QString serverId = identityChanged ? account.serverId : m_snapshot.serverId;
    const bool authorized = !serverId.isEmpty() && account.serverId == serverId
        && !account.userId.isEmpty()
        && account.state == AccountSessionState::SignedIn
        && (account.roles.contains(QStringLiteral("owner"))
            || account.roles.contains(QStringLiteral("admin")));
    if (identityChanged || (m_snapshot.authorized && !authorized))
    {
        m_accountIdentity = identity;
        invalidateRequests();
        m_snapshot = {};
        m_snapshot.serverId = serverId;
    }
    m_snapshot.authorized = authorized;
    notifyObservers();
}

void ServerAdministrationRuntime::invalidateRequests()
{
    ++m_generation;
    const QPointer<QNetworkReply> reply = m_reply;
    m_reply = nullptr;
    if (reply)
    {
        reply->abort();
        if (reply) reply->deleteLater();
    }
}

void ServerAdministrationRuntime::request(
    const QString& path,
    const QJsonObject* body,
    bool accountRequired,
    std::function<void(const QJsonObject&)> accept)
{
    if (accountRequired && !m_snapshot.authorized)
    {
        fail(QStringLiteral("当前账户无服务器管理权限"));
        return;
    }
    if (m_snapshot.busy)
    {
        m_snapshot.errorMessage = QStringLiteral("已有管理请求正在执行，请稍候重试");
        notifyObservers();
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

    const quint64 generation = m_generation;
    m_snapshot.busy = true;
    m_snapshot.errorMessage.clear();
    notifyObservers();
    if (generation != m_generation) return;
    QNetworkRequest networkRequest(base.resolved(QUrl(path)));
    networkRequest.setTransferTimeout(30000);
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
    m_reply = reply;
    auto rejection = std::make_shared<QString>();
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, generation, rejection, accept = std::move(accept)]() {
        if (generation != m_generation)
        {
            reply->deleteLater();
            return;
        }
        m_reply = nullptr;
        const QJsonObject envelope = QJsonDocument::fromJson(reply->readAll()).object();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        m_snapshot.busy = false;
        if (!rejection->isEmpty() || reply->error() != QNetworkReply::NoError
            || status < 200 || status >= 300)
        {
            if (status == 401 || status == 403)
            {
                const QString serverId = m_snapshot.serverId;
                m_snapshot = {};
                m_snapshot.serverId = serverId;
            }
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
        if (generation != m_generation) return;
        m_snapshot.errorMessage.clear();
        notifyObservers();
    });
}

void ServerAdministrationRuntime::applyAdminStatus(const QJsonObject& payload)
{
    m_snapshot.statusKnown = true;
    m_snapshot.initialized = payload.value(QStringLiteral("initialized")).toBool(true);
    m_snapshot.capabilities.clear();
    for (const QJsonValue& value : payload.value(QStringLiteral("capabilities")).toArray())
        m_snapshot.capabilities.append(value.toString());
    m_snapshot.statusMessage = QStringLiteral("管理员会话已连接");
    if (m_snapshot.capabilities.contains(QStringLiteral("upload-review")))
        loadPendingUploads();
}

void ServerAdministrationRuntime::applyUploads(const QJsonObject& payload)
{
    QList<ServerAdminUpload> uploads;
    for (const QJsonValue& value : payload.value(QStringLiteral("uploads")).toArray())
    {
        const QJsonObject row = value.toObject();
        ServerAdminUpload upload;
        upload.uploadId = row.value(QStringLiteral("uploadId")).toString();
        upload.uploader = row.value(QStringLiteral("username")).toString();
        upload.originalName = row.value(QStringLiteral("originalName")).toString();
        upload.size = row.value(QStringLiteral("size")).toVariant().toLongLong();
        upload.submittedAt = row.value(QStringLiteral("createdAt")).toString();
        upload.state = row.value(QStringLiteral("status")).toString();
        upload.failureDetail = row.value(QStringLiteral("reviewDetail")).toString();
        uploads.append(upload);
    }
    m_snapshot.uploads = uploads;
    m_snapshot.statusMessage = QStringLiteral("待处理上传：%1 项").arg(uploads.size());
}

void ServerAdministrationRuntime::completeUploadCommand(const QJsonObject& payload)
{
    const QString state = payload.value(QStringLiteral("status")).toString();
    const QString detail = payload.value(QStringLiteral("detail")).toString();
    m_snapshot.statusMessage = detail.isEmpty()
        ? QStringLiteral("审核状态：%1").arg(state)
        : QStringLiteral("审核状态：%1（%2）").arg(state, detail);
    loadPendingUploads();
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
