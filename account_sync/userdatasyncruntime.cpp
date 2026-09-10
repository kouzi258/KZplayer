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
#include <QUrlQuery>

namespace
{
constexpr int mutationBatchSize = 100;
constexpr int changePageSize = 200;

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
        m_accountSession->observe(this, [this]() {
            const AccountSessionSnapshot session = m_accountSession->snapshot();
            if (m_coordinator)
            {
                m_coordinator->setAccountId(
                    session.state == AccountSessionState::SignedIn ? session.userId : QString());
            }
            if (m_waitingForSession && session.state == AccountSessionState::SignedIn)
            {
                m_waitingForSession = false;
                synchronize();
            }
            refreshSnapshot();
            notifyObservers();
        });
    }
}

UserDataSyncSnapshot UserDataSyncRuntime::snapshot() const
{
    return m_snapshot;
}

void UserDataSyncRuntime::synchronize()
{
    if (m_snapshot.synchronizing)
    {
        m_repeatRequested = true;
        return;
    }
    if (!m_accountSession || !m_coordinator || !m_network)
    {
        fail(QStringLiteral("同步依赖不可用"));
        return;
    }
    const AccountSessionSnapshot session = m_accountSession->snapshot();
    if (session.state != AccountSessionState::SignedIn
        || !m_accountSession->accountRequestContext().isValid())
    {
        m_waitingForSession = true;
        m_accountSession->ensureAccessToken();
        fail(QStringLiteral("等待账户会话就绪"));
        return;
    }

    m_coordinator->setAccountId(session.userId);
    m_snapshot.accountId = session.userId;
    m_snapshot.synchronizing = true;
    m_snapshot.errorMessage.clear();
    refreshSnapshot();
    notifyObservers();
    uploadPending();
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
    m_coordinator->setAccountId(
        session.state == AccountSessionState::SignedIn ? session.userId : QString());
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
    const QList<SyncedInboxMessage> messages = inbox();
    for (SyncedInboxMessage message : messages)
    {
        if (message.messageId != messageId) continue;
        message.read = true;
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

bool UserDataSyncRuntime::archiveInboxMessage(
    const QString& messageId,
    QString* errorMessage)
{
    const QList<SyncedInboxMessage> messages = inbox();
    for (SyncedInboxMessage message : messages)
    {
        if (message.messageId != messageId) continue;
        message.archived = true;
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

void UserDataSyncRuntime::observe(QObject* context, std::function<void()> observer)
{
    if (context && observer) m_observers.append({context, std::move(observer)});
}

void UserDataSyncRuntime::uploadPending()
{
    QString error;
    const QList<PendingUserMutation> pending =
        m_coordinator->pendingMutations(mutationBatchSize, &error);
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
    for (const PendingUserMutation& mutation : pending)
    {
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
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection]() {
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
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection]() {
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
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection]() {
        handleBootstrapReply(reply, *rejection);
    });
}

void UserDataSyncRuntime::requestInbox()
{
    const auto rejection = std::make_shared<QString>();
    QNetworkReply* reply = get(QStringLiteral("/v1/inbox?limit=200"), rejection);
    if (!reply)
    {
        fail(*rejection);
        return;
    }
    connect(reply, &QNetworkReply::finished, this, [this, reply, rejection]() {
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
        if (status == 409 || status == 410) requestBootstrap();
        else fail(error);
        return;
    }
    for (const QJsonValue& value : payload.value(QStringLiteral("results")).toArray())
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
    pullChanges();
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
        if (status == 409 || status == 410) requestBootstrap();
        else fail(error);
        return;
    }
    const qint64 cursor = static_cast<qint64>(
        payload.value(QStringLiteral("toRevision")).toDouble(m_coordinator->cursor()));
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
        fail(error);
        return;
    }
    QList<SyncedInboxMessage> messages;
    const qint64 revision = static_cast<qint64>(
        payload.value(QStringLiteral("revision")).toDouble(m_coordinator->cursor()));
    for (const QJsonValue& value : payload.value(QStringLiteral("items")).toArray())
    {
        const QJsonObject item = value.toObject();
        messages.append(SyncedInboxMessage{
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
    if (!m_coordinator->replaceInboxMessages(messages, revision, &error))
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
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    PinnedRequestPolicy::applyHeaders(request, context);
    QNetworkReply* reply = m_network->post(
        request, QJsonDocument(body).toJson(QJsonDocument::Compact));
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
    PinnedRequestPolicy::applyHeaders(request, context);
    QNetworkReply* reply = m_network->get(request);
    PinnedRequestPolicy::attachTlsGuard(
        reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    return reply;
}

void UserDataSyncRuntime::finish()
{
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
    for (const auto& callback : callbacks) callback();
}
