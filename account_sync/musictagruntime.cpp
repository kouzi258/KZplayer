#include "musictagruntime.h"

#include "accountsessionruntime.h"
#include "lan_connection/pinnedrequestpolicy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUuid>

#include <utility>

namespace
{
QString prominenceName(MusicTagProminence prominence)
{
    return prominence == MusicTagProminence::Primary
        ? QStringLiteral("primary") : QStringLiteral("secondary");
}

MusicTagProminence prominence(const QString& value)
{
    return value == QStringLiteral("primary")
        ? MusicTagProminence::Primary : MusicTagProminence::Secondary;
}

MusicTagProposalState proposalState(const QString& value)
{
    if (value == QStringLiteral("accepted")) return MusicTagProposalState::Accepted;
    if (value == QStringLiteral("merged")) return MusicTagProposalState::Merged;
    if (value == QStringLiteral("rejected")) return MusicTagProposalState::Rejected;
    return MusicTagProposalState::Pending;
}

MusicTagProposalView proposal(const QJsonObject& row)
{
    return {
        row.value(QStringLiteral("proposalId")).toString(),
        row.value(QStringLiteral("uploadId")).toString(),
        row.value(QStringLiteral("musicId")).toString(),
        row.value(QStringLiteral("proposerAccountId")).toString(),
        row.value(QStringLiteral("enteredTitle")).toString(),
        prominence(row.value(QStringLiteral("requestedProminence")).toString()),
        proposalState(row.value(QStringLiteral("state")).toString()),
        row.value(QStringLiteral("resolvedTagKey")).toString(),
        row.value(QStringLiteral("reason")).toString()
    };
}
}

MusicTagRuntime::MusicTagRuntime(AccountSessionRuntime* accountSession, QObject* parent)
    : MusicTagRuntime({
          [accountSession]() {
              return accountSession ? accountSession->snapshot() : AccountSessionSnapshot{};
          },
          [accountSession]() {
              return accountSession ? accountSession->accountRequestContext() : LanRequestContext{};
          },
          [accountSession]() {
              return accountSession ? accountSession->serverBaseUrl() : QUrl{};
          }}, nullptr, parent)
{
    if (accountSession)
        accountSession->observe(this, [this]() { refreshAuthorization(); });
}

MusicTagRuntime::MusicTagRuntime(MusicTagRuntimeContext context,
                                 QNetworkAccessManager* network,
                                 QObject* parent)
    : QObject(parent)
    , m_context(std::move(context))
    , m_network(network)
{
    if (!m_network)
    {
        m_ownedNetwork = std::make_unique<QNetworkAccessManager>();
        m_network = m_ownedNetwork.get();
    }
    refreshAuthorization();
}

MusicTagServiceSnapshot MusicTagRuntime::snapshot() const { return m_snapshot; }

void MusicTagRuntime::searchCanonical(const QString& query)
{
    const QString normalized = query.trimmed();
    request(QStringLiteral("/tags"), nullptr,
            [this, normalized](const QJsonObject& payload) {
        QList<MusicTagDefinition> tags;
        for (const QJsonValue& value : payload.value(QStringLiteral("list")).toArray())
        {
            const QJsonObject row = value.toObject();
            const QString title = row.value(QStringLiteral("title")).toString();
            if (!normalized.isEmpty() && !title.contains(normalized, Qt::CaseInsensitive))
                continue;
            tags.append({row.value(QStringLiteral("tag_key")).toString(), title,
                         row.value(QStringLiteral("description")).toString(),
                         row.value(QStringLiteral("color")).toString()});
        }
        m_snapshot.canonicalTags = tags;
        m_snapshot.statusMessage = tr("找到 %1 个标签").arg(tags.size());
    });
}

void MusicTagRuntime::loadUploadProposals(const QString& uploadId)
{
    const QString normalized = uploadId.trimmed();
    if (normalized.isEmpty()) { fail(tr("请选择已提交的上传任务")); return; }
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(normalized));
    request(QStringLiteral("/v1/uploads/%1/tag-proposals").arg(encoded), nullptr,
            [this, normalized](const QJsonObject& payload) {
        m_snapshot.activeUploadId = normalized;
        applyProposals(payload, QStringLiteral("proposals"), &m_snapshot.uploadProposals);
        m_snapshot.statusMessage = tr("当前上传有 %1 个标签提案")
            .arg(m_snapshot.uploadProposals.size());
    });
}

void MusicTagRuntime::submitUploadProposal(const QString& uploadId,
                                           const QString& operationId,
                                           const QString& title,
                                           MusicTagProminence value)
{
    const QString normalizedUpload = uploadId.trimmed();
    const QString normalizedTitle = title.trimmed();
    if (normalizedUpload.isEmpty() || normalizedTitle.isEmpty())
    { fail(tr("上传任务和标签名称不能为空")); return; }
    QJsonObject body{{QStringLiteral("operationId"), operationId.trimmed().isEmpty()
                          ? QUuid::createUuid().toString(QUuid::WithoutBraces)
                          : operationId.trimmed()},
                     {QStringLiteral("enteredTitle"), normalizedTitle},
                     {QStringLiteral("requestedProminence"), prominenceName(value)}};
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(normalizedUpload));
    request(QStringLiteral("/v1/uploads/%1/tag-proposals").arg(encoded), &body,
            [this, normalizedUpload](const QJsonObject&) {
        m_snapshot.statusMessage = tr("标签提案已提交审核");
        loadUploadProposals(normalizedUpload);
    });
}

void MusicTagRuntime::loadPendingProposals()
{
    refreshAuthorization();
    if (!m_snapshot.canModerate) { fail(tr("当前账户没有标签审核权限")); return; }
    request(QStringLiteral("/v1/admin/tag-proposals?limit=200&offset=0"), nullptr,
            [this](const QJsonObject& payload) {
        applyProposals(payload, QStringLiteral("proposals"), &m_snapshot.pendingProposals);
        m_snapshot.statusMessage = tr("待审核标签：%1 项")
            .arg(m_snapshot.pendingProposals.size());
    });
}

void MusicTagRuntime::reviewProposal(const QString& proposalId,
                                     const MusicTagReviewDecision& decision)
{
    refreshAuthorization();
    if (!m_snapshot.canModerate) { fail(tr("当前账户没有标签审核权限")); return; }
    const QString normalized = proposalId.trimmed();
    if (normalized.isEmpty()) { fail(tr("请选择标签提案")); return; }
    QJsonObject body{{QStringLiteral("prominence"), prominenceName(decision.prominence)}};
    if (decision.kind == MusicTagReviewDecision::Kind::Merge)
    {
        body.insert(QStringLiteral("kind"), QStringLiteral("merge"));
        body.insert(QStringLiteral("targetTagKey"), decision.targetTagKey.trimmed());
    }
    else if (decision.kind == MusicTagReviewDecision::Kind::Reject)
    {
        body = {{QStringLiteral("kind"), QStringLiteral("reject")},
                {QStringLiteral("reason"), decision.reason.trimmed()}};
    }
    else body.insert(QStringLiteral("kind"), QStringLiteral("accept"));
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(normalized));
    request(QStringLiteral("/v1/admin/tag-proposals/%1/review").arg(encoded), &body,
            [this](const QJsonObject&) {
        m_snapshot.statusMessage = tr("标签审核结果已保存");
        loadPendingProposals();
    });
}

void MusicTagRuntime::observe(QObject* context, std::function<void()> observer)
{
    if (context && observer) m_observers.append({context, std::move(observer)});
}

void MusicTagRuntime::request(const QString& path, const QJsonObject* body, Accept accept)
{
    refreshAuthorization();
    if (m_snapshot.busy) { fail(tr("已有标签请求正在执行")); return; }
    const LanRequestContext context = m_context.requestContext
        ? m_context.requestContext() : LanRequestContext{};
    const QUrl base = m_context.baseUrl ? m_context.baseUrl() : QUrl{};
    if (!context.isValid() || !base.isValid())
    { fail(tr("请先登录已配对服务器账户")); return; }
    const quint64 generation = m_generation;
    m_snapshot.busy = true;
    m_snapshot.errorMessage.clear();
    notifyObservers();
    if (generation != m_generation) return;
    QNetworkRequest request(base.resolved(QUrl(path)));
    PinnedRequestPolicy::applyHeaders(request, context);
    if (body)
    {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        m_reply = m_network->post(request, QJsonDocument(*body).toJson(QJsonDocument::Compact));
    }
    else m_reply = m_network->get(request);
    auto rejection = std::make_shared<QString>();
    PinnedRequestPolicy::attachTlsGuard(
        m_reply, context, this,
        [rejection](const QString& message) { *rejection = message; });
    connect(m_reply, &QNetworkReply::finished, this,
            [this, reply = m_reply, generation, rejection, accept = std::move(accept)]() {
        if (!reply) return;
        if (generation != m_generation)
        {
            reply->deleteLater();
            return;
        }
        refreshAuthorization();
        if (generation != m_generation)
        {
            reply->deleteLater();
            return;
        }
        const QJsonObject envelope = QJsonDocument::fromJson(reply->readAll()).object();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        m_snapshot.busy = false;
        m_reply = nullptr;
        if (!rejection->isEmpty() || reply->error() != QNetworkReply::NoError
            || status < 200 || status >= 300)
        {
            const QString message = !rejection->isEmpty() ? *rejection
                : envelope.value(QStringLiteral("message")).toString(reply->errorString());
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

void MusicTagRuntime::applyProposals(const QJsonObject& payload,
                                     const QString& field,
                                     QList<MusicTagProposalView>* destination)
{
    QList<MusicTagProposalView> rows;
    for (const QJsonValue& value : payload.value(field).toArray())
        rows.append(proposal(value.toObject()));
    *destination = rows;
}

void MusicTagRuntime::refreshAuthorization()
{
    const AccountSessionSnapshot account = m_context.account
        ? m_context.account() : AccountSessionSnapshot{};
    const QString identity = account.serverId + QLatin1Char('\n') + account.userId;
    const bool canModerate = !account.userId.isEmpty()
        && account.state == AccountSessionState::SignedIn
        && (account.roles.contains(QStringLiteral("owner"))
            || account.roles.contains(QStringLiteral("admin")));
    const bool changed = identity != m_accountIdentity || canModerate != m_snapshot.canModerate;
    if (!changed) return;
    ++m_generation;
    m_accountIdentity = identity;
    const QPointer<QNetworkReply> reply = m_reply;
    m_reply = nullptr;
    if (reply)
    {
        reply->abort();
        if (reply) reply->deleteLater();
    }
    m_snapshot = {};
    m_snapshot.canModerate = canModerate;
    notifyObservers();
}

void MusicTagRuntime::fail(const QString& message)
{
    m_snapshot.busy = false;
    m_snapshot.errorMessage = message;
    notifyObservers();
}

void MusicTagRuntime::notifyObservers()
{
    for (auto it = m_observers.begin(); it != m_observers.end();)
    {
        if (!it->context) it = m_observers.erase(it);
        else { it->callback(); ++it; }
    }
}
