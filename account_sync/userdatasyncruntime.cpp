#include "userdatasyncruntime.h"

#include "accountsessionruntime.h"
#include "lan_connection/pinnedrequestpolicy.h"
#include "library_core/libraryuserdatacoordinator.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>
#include <cmath>
#include <utility>

namespace
{
constexpr int mutationBatchSize = 100;
constexpr int changePageSize = 200;

QString sessionIdentity(const AccountSessionSnapshot& session)
{
    if ((session.state != AccountSessionState::SignedIn
         && session.state != AccountSessionState::Refreshing
         && session.state != AccountSessionState::Failed)
        || session.serverId.isEmpty() || session.userId.isEmpty()) return {};
    return QString::fromUtf8(QJsonDocument(QJsonArray{session.serverId, session.userId})
                                 .toJson(QJsonDocument::Compact));
}

bool parseEnvelope(
    QNetworkReply* reply,
    const QString& rejection,
    QJsonObject* payload,
    int* status,
    QString* errorMessage)
{
    *status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(reply->readAll(), &parseError);
    const QJsonObject object = document.isObject() ? document.object() : QJsonObject{};
    if (!rejection.isEmpty() || reply->error() != QNetworkReply::NoError
        || *status < 200 || *status >= 300)
    {
        *errorMessage = !rejection.isEmpty()
            ? rejection
            : object.value(QStringLiteral("message")).toString(reply->errorString());
        return false;
    }
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        *errorMessage = QStringLiteral("同步响应格式无效");
        return false;
    }
    if (!object.value(QStringLiteral("payload")).isObject())
    {
        *errorMessage = QStringLiteral("同步响应缺少有效数据");
        return false;
    }
    *payload = object.value(QStringLiteral("payload")).toObject();
    return true;
}

QList<RemoteUserDataChange> parseChanges(const QJsonArray& values)
{
    QList<RemoteUserDataChange> changes;
    changes.reserve(values.size());
    for (const QJsonValue& value : values)
    {
        const QJsonObject object = value.toObject();
        changes.append(RemoteUserDataChange{
            object.value(QStringLiteral("entity")).toString(),
            object.value(QStringLiteral("entityId")).toString(),
            static_cast<qint64>(object.value(QStringLiteral("revision")).toDouble()),
            object.value(QStringLiteral("payload")).toObject()});
    }
    return changes;
}

QList<RemoteUserDataChange> parseBootstrap(const QJsonObject& payload)
{
    QList<RemoteUserDataChange> changes;
    const auto append = [&changes](const QString& type, const QString& id,
                                   qint64 revision, QJsonObject body) {
        changes.append(RemoteUserDataChange{type, id, revision, std::move(body)});
    };
    for (const QJsonValue& value : payload.value(QStringLiteral("favorites")).toArray())
    {
        const QJsonObject item = value.toObject();
        append(QStringLiteral("favorite"), item.value(QStringLiteral("entityId")).toString(),
               static_cast<qint64>(item.value(QStringLiteral("revision")).toDouble()),
               {{QStringLiteral("liked"), item.value(QStringLiteral("liked"))}});
    }
    for (const QJsonValue& value : payload.value(QStringLiteral("playlists")).toArray())
    {
        const QJsonObject item = value.toObject();
        append(QStringLiteral("playlist"), item.value(QStringLiteral("playlistId")).toString(),
               static_cast<qint64>(item.value(QStringLiteral("revision")).toDouble()), item);
    }
    for (const QJsonValue& value : payload.value(QStringLiteral("playlistItems")).toArray())
    {
        const QJsonObject item = value.toObject();
        append(QStringLiteral("playlistItem"), item.value(QStringLiteral("itemId")).toString(),
               static_cast<qint64>(item.value(QStringLiteral("revision")).toDouble()), item);
    }
    for (const QJsonValue& value : payload.value(QStringLiteral("history")).toArray())
    {
        const QJsonObject item = value.toObject();
        append(QStringLiteral("history"), item.value(QStringLiteral("historyId")).toString(),
               static_cast<qint64>(item.value(QStringLiteral("revision")).toDouble()), item);
    }
    for (const QJsonValue& value : payload.value(QStringLiteral("inboxStates")).toArray())
    {
        const QJsonObject item = value.toObject();
        append(QStringLiteral("inboxState"), item.value(QStringLiteral("messageId")).toString(),
               static_cast<qint64>(item.value(QStringLiteral("revision")).toDouble()), item);
    }
    return changes;
}
}

UserDataSyncRuntime::UserDataSyncRuntime(
    AccountSessionRuntime* accountSession,
    LibraryUserDataCoordinator* coordinator,
    QObject* parent)
    : UserDataSyncRuntime(accountSession, coordinator, nullptr, parent)
{
}

UserDataSyncRuntime::UserDataSyncRuntime(
    AccountSessionRuntime* accountSession,
    LibraryUserDataCoordinator* coordinator,
    QNetworkAccessManager* network,
    QObject* parent)
    : QObject(parent)
    , m_accountSession(accountSession)
    , m_coordinator(coordinator)
    , m_network(network)
{
    if (!m_network)
    {
        m_ownedNetwork = std::make_unique<QNetworkAccessManager>();
        m_network = m_ownedNetwork.get();
    }
    if (m_accountSession)
    {
        m_accountSession->observe(this, [this]() { handleSessionChanged(); });
        const AccountSessionSnapshot session = m_accountSession->snapshot();
        m_sessionState = session.state;
        m_sessionIdentity = sessionIdentity(session);
        if (m_coordinator)
            m_coordinator->setAccountId(m_sessionIdentity.isEmpty() ? QString() : session.userId);
        refreshSnapshot();
        QTimer::singleShot(0, this, [this]() {
            if (!m_snapshot.synchronizing && !m_sessionIdentity.isEmpty()) synchronize();
        });
    }
    auto* refreshTimer = new QTimer(this);
    refreshTimer->setObjectName(QStringLiteral("inboxRefreshTimer"));
    refreshTimer->setInterval(60000);
    connect(refreshTimer, &QTimer::timeout, this, [this]() {
        if (m_accountSession && !m_snapshot.synchronizing
            && m_accountSession->snapshot().state == AccountSessionState::SignedIn)
            synchronize();
    });
    refreshTimer->start();
}

void UserDataSyncRuntime::handleSessionChanged()
{
    const AccountSessionSnapshot session = m_accountSession->snapshot();
    const bool enteredSignedIn = session.state == AccountSessionState::SignedIn
        && m_sessionState != AccountSessionState::SignedIn;
    m_sessionState = session.state;
    const QString identity = sessionIdentity(session);
    const bool changed = identity != m_sessionIdentity;
    if (changed)
    {
        ++m_sessionGeneration;
        m_sessionIdentity = identity;
        m_repeatRequested = false;
        m_waitingForSession = false;
        m_authorizationRetried = false;
        m_resumeAuthorizationRetry = false;
        m_snapshot = {};
        m_inboxMessages.clear();
        m_inboxPages.clear();
        m_uploadedMutationIds.clear();
        if (m_activeReply)
        {
            QPointer<QNetworkReply> oldReply = m_activeReply;
            m_activeReply.clear();
            oldReply->abort();
            if (oldReply) oldReply->deleteLater();
        }
    }
    if (m_coordinator)
        m_coordinator->setAccountId(identity.isEmpty() ? QString() : session.userId);
    const quint64 generation = m_sessionGeneration;
    refreshSnapshot();
    notifyObservers();
    if (generation != m_sessionGeneration
        || m_accountSession->snapshot().state != session.state) return;
    if (session.state == AccountSessionState::SignedIn
        && (enteredSignedIn || changed || m_waitingForSession))
    {
        const bool retainAuthorizationRetry = m_resumeAuthorizationRetry;
        m_resumeAuthorizationRetry = false;
        m_waitingForSession = false;
        beginSynchronization(retainAuthorizationRetry);
    }
    else if (session.state == AccountSessionState::Failed && m_waitingForSession)
    {
        m_waitingForSession = false;
        m_resumeAuthorizationRetry = false;
        fail(session.errorMessage);
    }
}

bool UserDataSyncRuntime::acceptReply(QNetworkReply* reply, quint64 generation)
{
    if (generation != m_sessionGeneration || !m_snapshot.synchronizing
        || m_activeReply != reply)
    {
        reply->deleteLater();
        return false;
    }
    if (m_activeReply == reply) m_activeReply.clear();
    return true;
}

UserDataSyncSnapshot UserDataSyncRuntime::snapshot() const
{
    return m_snapshot;
}

void UserDataSyncRuntime::synchronize()
{
    beginSynchronization(false);
}

void UserDataSyncRuntime::setSynchronizationPrerequisite(std::function<bool()> prerequisite)
{
    m_synchronizationPrerequisite = std::move(prerequisite);
}

void UserDataSyncRuntime::beginSynchronization(bool retainAuthorizationRetry)
{
    if (m_snapshot.synchronizing)
    {
        m_repeatRequested = true;
        return;
    }
    // Extra refresh clicks (or the startup callback) must not reset the
    // authorization retry budget while the current token refresh is pending.
    if (m_waitingForSession && m_accountSession
        && m_accountSession->snapshot().state == AccountSessionState::Refreshing)
        return;
    if (!retainAuthorizationRetry) m_authorizationRetried = false;
    if (!m_accountSession || !m_coordinator || !m_network)
    {
        fail(QStringLiteral("同步依赖不可用"));
        return;
    }
    AccountSessionSnapshot session = m_accountSession->snapshot();
    if (session.state == AccountSessionState::SignedIn
        || (session.state == AccountSessionState::Failed && !session.userId.isEmpty()))
    {
        m_accountSession->ensureAccessToken();
        session = m_accountSession->snapshot();
    }
    if (session.state != AccountSessionState::SignedIn
        || !m_accountSession->accountRequestContext().isValid())
    {
        m_waitingForSession = session.state == AccountSessionState::Refreshing
            || session.state == AccountSessionState::Authenticating;
        fail(m_waitingForSession ? QStringLiteral("等待账户会话就绪")
                                : QStringLiteral("请先登录账户后同步"));
        return;
    }

    if (m_synchronizationPrerequisite && !m_synchronizationPrerequisite())
    {
        // No cursor advances and no pending mutations leave the device until ready.
        m_snapshot.errorMessage.clear();
        refreshSnapshot();
        notifyObservers();
        return;
    }
    m_coordinator->setAccountId(session.userId);
    m_waitingForSession = false;
    m_snapshot.accountId = session.userId;
    m_snapshot.synchronizing = true;
    m_snapshot.errorMessage.clear();
    const quint64 generation = m_sessionGeneration;
    refreshSnapshot();
    notifyObservers();
    if (generation != m_sessionGeneration || !m_snapshot.synchronizing) return;
    uploadPending();
}

bool UserDataSyncRuntime::recoverUnauthorized(
    int status, const QString& rejection, const QString& error)
{
    if (status != 401 || !rejection.isEmpty() || !m_accountSession
        || m_authorizationRetried) return false;
    m_authorizationRetried = true;
    m_resumeAuthorizationRetry = true;
    m_waitingForSession = true;
    const quint64 generation = m_sessionGeneration;
    fail(QStringLiteral("账户会话需要更新，正在重试"));
    if (generation != m_sessionGeneration) return true;
    m_accountSession->ensureAccessToken(true);
    if (generation != m_sessionGeneration) return true;
    if (m_accountSession->snapshot().state != AccountSessionState::Refreshing)
    {
        m_waitingForSession = false;
        m_resumeAuthorizationRetry = false;
        const QString sessionError = m_accountSession->snapshot().errorMessage;
        fail(sessionError.isEmpty() ? error : sessionError);
    }
    return true;
}

bool UserDataSyncRuntime::setFavorite(
    const HostMediaTrack& track,
    bool liked,
    QString* errorMessage)
{
    if (!m_coordinator)
    {
        if (errorMessage) *errorMessage = QStringLiteral("用户数据协调器不可用");
        return false;
    }
    const AccountSessionSnapshot session = m_accountSession
        ? m_accountSession->snapshot() : AccountSessionSnapshot{};
    m_coordinator->setAccountId(sessionIdentity(session).isEmpty() ? QString() : session.userId);
    const bool changed = m_coordinator->setFavorite(track, liked, errorMessage);
    refreshSnapshot();
    notifyObservers();
    if (changed && !m_coordinator->accountId().isEmpty()) synchronize();
    return changed;
}

bool UserDataSyncRuntime::keepFavoriteOnDevice(
    const QString& mediaId,
    QString* errorMessage)
{
    const bool changed = m_coordinator
        && m_coordinator->keepFavoriteOnDevice(mediaId, errorMessage);
    refreshSnapshot();
    notifyObservers();
    return changed;
}

bool UserDataSyncRuntime::hideFavoriteOnDevice(
    const QString& mediaId,
    QString* errorMessage)
{
    const bool changed = m_coordinator
        && m_coordinator->hideFavoriteOnDevice(mediaId, errorMessage);
    refreshSnapshot();
    notifyObservers();
    return changed;
}

QList<SyncedInboxMessage> UserDataSyncRuntime::inbox() const
{
    return m_coordinator ? m_coordinator->inbox() : QList<SyncedInboxMessage>{};
}

QList<SyncedInboxMessage> UserDataSyncRuntime::archivedInbox() const
{
    return m_coordinator ? m_coordinator->archivedInbox() : QList<SyncedInboxMessage>{};
}

int UserDataSyncRuntime::unreadInboxCount() const
{
    if (!m_coordinator || m_coordinator->accountId().isEmpty()) return 0;
    int count = 0;
    const QString accountId = m_coordinator->accountId();
    for (const SyncedInboxMessage& message : inbox())
    {
        if (message.accountId == accountId && !message.read
            && !message.archived && !message.deleted)
            ++count;
    }
    return count;
}

bool UserDataSyncRuntime::markInboxRead(
    const QString& messageId,
    QString* errorMessage)
{
    return updateInboxMessage(messageId, [](SyncedInboxMessage& message) {
        message.read = true;
    }, errorMessage);
}

bool UserDataSyncRuntime::archiveInboxMessage(
    const QString& messageId,
    QString* errorMessage)
{
    return updateInboxMessage(messageId, [](SyncedInboxMessage& message) {
        message.archived = true;
    }, errorMessage);
}

bool UserDataSyncRuntime::restoreInboxMessage(const QString& messageId, QString* errorMessage)
{
    return updateInboxMessage(messageId, [](SyncedInboxMessage& message) {
        message.archived = false;
    }, errorMessage);
}

bool UserDataSyncRuntime::deleteInboxMessage(const QString& messageId, QString* errorMessage)
{
    return updateInboxMessage(messageId, [](SyncedInboxMessage& message) {
        message.deleted = true;
    }, errorMessage);
}

bool UserDataSyncRuntime::updateInboxMessage(
    const QString& messageId,
    const std::function<void(SyncedInboxMessage&)>& update,
    QString* errorMessage)
{
    if (!m_coordinator || m_coordinator->accountId().isEmpty())
    {
        if (errorMessage) *errorMessage = QStringLiteral("请先登录账户");
        return false;
    }
    const QList<SyncedInboxMessage> messages = inbox() + archivedInbox();
    for (SyncedInboxMessage message : messages)
    {
        if (message.messageId != messageId) continue;
        const SyncedInboxMessage previous = message;
        update(message);
        if (message.read == previous.read && message.archived == previous.archived
            && message.deleted == previous.deleted) return true;
        const bool changed = m_coordinator->setInboxState(message, errorMessage);
        if (changed)
        {
            refreshSnapshot();
            notifyObservers();
            synchronize();
        }
        return changed;
    }
    if (errorMessage) *errorMessage = QStringLiteral("站内信不存在");
    return false;
}

bool UserDataSyncRuntime::markAllInboxRead(QString* errorMessage)
{
    if (!m_coordinator || m_coordinator->accountId().isEmpty())
    {
        if (errorMessage) *errorMessage = QStringLiteral("请先登录账户");
        return false;
    }
    bool changed = false;
    bool ok = true;
    for (SyncedInboxMessage message : inbox())
    {
        if (message.read) continue;
        message.read = true;
        if (!m_coordinator->setInboxState(message, errorMessage))
        {
            ok = false;
            break;
        }
        changed = true;
    }
    if (changed)
    {
        refreshSnapshot();
        notifyObservers();
        synchronize();
    }
    return ok;
}

void UserDataSyncRuntime::observe(QObject* context, std::function<void()> observer)
{
    if (context && observer) m_observers.append({context, std::move(observer)});
}

void UserDataSyncRuntime::uploadPending()
{
    QString error;
    const auto session = m_accountSession ? m_accountSession->snapshot() : AccountSessionSnapshot{};
    const QString commandScope = QString::fromUtf8(QJsonDocument(
        QJsonArray{session.serverId,session.userId}).toJson(QJsonDocument::Compact));
    const QList<PendingUserMutation> pending =
        m_coordinator->pendingMutations(mutationBatchSize, &error, commandScope);
    if (!error.isEmpty())
    {
        fail(error);
        return;
    }
    if (pending.isEmpty())
    {
        pullChanges();
        return;
    }

    QJsonArray mutations;
    m_uploadedMutationIds.clear();
    for (const PendingUserMutation& mutation : pending)
    {
        m_uploadedMutationIds.append(mutation.mutationId);
        mutations.append(QJsonObject{
            {QStringLiteral("mutationId"), mutation.mutationId},
            {QStringLiteral("entity"), mutation.entityType},
            {QStringLiteral("operation"), QStringLiteral("set")},
            {QStringLiteral("entityId"), mutation.entityId},
            {QStringLiteral("baseRevision"), mutation.baseRevision},
            {QStringLiteral("payload"), mutation.payload}
        });
    }
    const auto rejection = std::make_shared<QString>();
    QNetworkReply* reply = post(
        QStringLiteral("/v1/sync/mutations"),
        {{QStringLiteral("mutations"), mutations}}, rejection);
    if (!reply)
    {
        fail(*rejection);
        return;
    }
    const quint64 generation = m_sessionGeneration;
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection, generation]() {
        if (!acceptReply(reply, generation)) return;
        handleUploadReply(reply, *rejection);
    });
}

void UserDataSyncRuntime::pullChanges()
{
    const qint64 cursor = m_coordinator->cursor();
    const QString path = QStringLiteral("/v1/sync/changes?cursor=%1&limit=%2")
        .arg(cursor).arg(changePageSize);
    const auto rejection = std::make_shared<QString>();
    QNetworkReply* reply = get(path, rejection);
    if (!reply)
    {
        fail(*rejection);
        return;
    }
    const quint64 generation = m_sessionGeneration;
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection, generation]() {
        if (!acceptReply(reply, generation)) return;
        handleChangesReply(reply, *rejection);
    });
}

void UserDataSyncRuntime::requestBootstrap()
{
    const auto rejection = std::make_shared<QString>();
    QNetworkReply* reply = get(QStringLiteral("/v1/sync/bootstrap"), rejection);
    if (!reply)
    {
        fail(*rejection);
        return;
    }
    const quint64 generation = m_sessionGeneration;
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection, generation]() {
        if (!acceptReply(reply, generation)) return;
        handleBootstrapReply(reply, *rejection);
    });
}

void UserDataSyncRuntime::requestInbox(const QString& before)
{
    if (before.isEmpty())
    {
        m_inboxMessages.clear();
        m_inboxPages.clear();
    }
    m_inboxPages.insert(before);
    QUrl url(QStringLiteral("/v1/inbox"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("limit"), QStringLiteral("200"));
    if (!before.isEmpty()) query.addQueryItem(QStringLiteral("before"), before);
    url.setQuery(query);
    const auto rejection = std::make_shared<QString>();
    QNetworkReply* reply = get(url.toString(QUrl::FullyEncoded), rejection);
    if (!reply)
    {
        fail(*rejection);
        return;
    }
    const quint64 generation = m_sessionGeneration;
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection, generation]() {
        if (!acceptReply(reply, generation)) return;
        handleInboxReply(reply, *rejection);
    });
}

void UserDataSyncRuntime::handleUploadReply(
    QNetworkReply* reply,
    const QString& rejection)
{
    QJsonObject payload;
    int status = 0;
    QString error;
    const bool ok = parseEnvelope(reply, rejection, &payload, &status, &error);
    reply->deleteLater();
    if (!ok)
    {
        if (recoverUnauthorized(status, rejection, error)) return;
        if (status == 409 || status == 410) requestBootstrap();
        else fail(error);
        return;
    }
    const QJsonValue results = payload.value(QStringLiteral("results"));
    QSet<QString> expected(m_uploadedMutationIds.cbegin(), m_uploadedMutationIds.cend());
    if (!results.isArray() || results.toArray().size() != expected.size())
    {
        fail(QStringLiteral("同步确认不完整，待同步操作已保留"));
        return;
    }
    for (const QJsonValue& value : results.toArray())
    {
        const QJsonObject result = value.toObject();
        const QJsonValue revision = result.value(QStringLiteral("revision"));
        if (!expected.remove(result.value(QStringLiteral("mutationId")).toString())
            || !revision.isDouble() || revision.toDouble() < 0
            || revision.toDouble() > 9007199254740991.0
            || std::floor(revision.toDouble()) != revision.toDouble())
        {
            fail(QStringLiteral("同步确认无效，待同步操作已保留"));
            return;
        }
    }
    for (const QJsonValue& value : results.toArray())
    {
        const QJsonObject result = value.toObject();
        if (!m_coordinator->acknowledge(
                result.value(QStringLiteral("mutationId")).toString(),
                static_cast<qint64>(result.value(QStringLiteral("revision")).toDouble()),
                &error))
        {
            fail(error);
            return;
        }
    }
    m_uploadedMutationIds.clear();
    uploadPending();
}

void UserDataSyncRuntime::handleChangesReply(
    QNetworkReply* reply,
    const QString& rejection)
{
    QJsonObject payload;
    int status = 0;
    QString error;
    const bool ok = parseEnvelope(reply, rejection, &payload, &status, &error);
    reply->deleteLater();
    if (!ok)
    {
        if (recoverUnauthorized(status, rejection, error)) return;
        if (status == 409 || status == 410) requestBootstrap();
        else fail(error);
        return;
    }
    const qint64 cursor = static_cast<qint64>(
        payload.value(QStringLiteral("toRevision")).toDouble(m_coordinator->cursor()));
    if (payload.value(QStringLiteral("hasMore")).toBool()
        && cursor <= m_coordinator->cursor())
    {
        fail(QStringLiteral("同步分页游标未前进"));
        return;
    }
    if (!m_coordinator->applyRemoteChanges(
            parseChanges(payload.value(QStringLiteral("changes")).toArray()),
            cursor, false, &error))
    {
        fail(error);
        return;
    }
    if (payload.value(QStringLiteral("hasMore")).toBool()) pullChanges();
    else requestInbox();
}

void UserDataSyncRuntime::handleBootstrapReply(
    QNetworkReply* reply,
    const QString& rejection)
{
    QJsonObject payload;
    int status = 0;
    QString error;
    const bool ok = parseEnvelope(reply, rejection, &payload, &status, &error);
    reply->deleteLater();
    if (!ok)
    {
        if (recoverUnauthorized(status, rejection, error)) return;
        fail(error);
        return;
    }
    const qint64 revision = static_cast<qint64>(
        payload.value(QStringLiteral("revision")).toDouble());
    if (!m_coordinator->applyRemoteChanges(
            parseBootstrap(payload), revision, true, &error))
    {
        fail(error);
        return;
    }
    uploadPending();
}

void UserDataSyncRuntime::handleInboxReply(
    QNetworkReply* reply,
    const QString& rejection)
{
    QJsonObject payload;
    int status = 0;
    QString error;
    const bool ok = parseEnvelope(reply, rejection, &payload, &status, &error);
    reply->deleteLater();
    if (!ok)
    {
        if (recoverUnauthorized(status, rejection, error)) return;
        fail(error);
        return;
    }
    if (!payload.value(QStringLiteral("items")).isArray())
    {
        fail(QStringLiteral("站内信响应缺少有效列表"));
        return;
    }
    const qint64 revision = static_cast<qint64>(
        payload.value(QStringLiteral("revision")).toDouble(m_coordinator->cursor()));
    for (const QJsonValue& value : payload.value(QStringLiteral("items")).toArray())
    {
        const QJsonObject item = value.toObject();
        if (item.value(QStringLiteral("messageId")).toString().isEmpty())
        {
            fail(QStringLiteral("站内信响应包含无效消息"));
            return;
        }
        m_inboxMessages.append(SyncedInboxMessage{
            item.value(QStringLiteral("messageId")).toString(),
            m_snapshot.accountId,
            item.value(QStringLiteral("subject")).toString(),
            item.value(QStringLiteral("body")).toString(),
            item.value(QStringLiteral("isRead")).toBool(),
            item.value(QStringLiteral("isArchived")).toBool(),
            false,
            revision,
            item.value(QStringLiteral("category")).toString(),
            item.value(QStringLiteral("sender")).toString(),
            item.value(QStringLiteral("receivedAt")).toString()});
    }
    if (payload.value(QStringLiteral("hasMore")).toBool())
    {
        const QString nextBefore = payload.value(QStringLiteral("nextBefore")).toString();
        if (nextBefore.isEmpty() || m_inboxPages.contains(nextBefore))
        {
            fail(QStringLiteral("站内信分页游标无效"));
            return;
        }
        requestInbox(nextBefore);
        return;
    }
    if (!m_coordinator->replaceInboxMessages(m_inboxMessages, revision, &error))
    {
        fail(error);
        return;
    }
    finish();
}

QNetworkReply* UserDataSyncRuntime::post(
    const QString& path,
    const QJsonObject& body,
    std::shared_ptr<QString> rejection)
{
    const LanRequestContext context = m_accountSession->accountRequestContext();
    const QUrl base = m_accountSession->serverBaseUrl();
    if (!context.isValid() || !base.isValid())
    {
        *rejection = QStringLiteral("账户请求上下文不可用");
        return nullptr;
    }
    QNetworkRequest request(base.resolved(QUrl(path)));
    request.setTransferTimeout(30000);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    PinnedRequestPolicy::applyHeaders(request, context);
    QNetworkReply* reply = m_network->post(
        request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    m_activeReply = reply;
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    return reply;
}

QNetworkReply* UserDataSyncRuntime::get(
    const QString& path,
    std::shared_ptr<QString> rejection)
{
    const LanRequestContext context = m_accountSession->accountRequestContext();
    const QUrl base = m_accountSession->serverBaseUrl();
    if (!context.isValid() || !base.isValid())
    {
        *rejection = QStringLiteral("账户请求上下文不可用");
        return nullptr;
    }
    QNetworkRequest request(base.resolved(QUrl(path)));
    request.setTransferTimeout(30000);
    PinnedRequestPolicy::applyHeaders(request, context);
    QNetworkReply* reply = m_network->get(request);
    m_activeReply = reply;
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    return reply;
}

void UserDataSyncRuntime::finish()
{
    m_inboxMessages.clear();
    m_inboxPages.clear();
    m_snapshot.synchronizing = false;
    m_snapshot.errorMessage.clear();
    refreshSnapshot();
    notifyObservers();
    if (m_repeatRequested)
    {
        m_repeatRequested = false;
        synchronize();
    }
}

void UserDataSyncRuntime::fail(const QString& message)
{
    m_snapshot.synchronizing = false;
    m_snapshot.errorMessage = message;
    m_repeatRequested = false;
    m_inboxMessages.clear();
    m_inboxPages.clear();
    refreshSnapshot();
    notifyObservers();
}

void UserDataSyncRuntime::refreshSnapshot()
{
    if (!m_coordinator) return;
    m_snapshot.accountId = m_coordinator->accountId();
    m_snapshot.cursor = m_coordinator->cursor();
    m_snapshot.pendingCount = m_coordinator->pendingCount();
    m_snapshot.unreadInboxCount = unreadInboxCount();
}

void UserDataSyncRuntime::notifyObservers()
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
    for (const auto& observer : callbacks)
        if (observer.context) observer.callback();
}
