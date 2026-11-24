#include "account_sync/musictagruntime.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QtTest>

#include <cstring>

class TagReply final : public QNetworkReply
{
public:
    TagReply(QNetworkAccessManager::Operation operation,
             const QNetworkRequest& request,
             QObject* parent)
        : QNetworkReply(parent)
    {
        setOperation(operation);
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    void abort() override { setError(OperationCanceledError, QStringLiteral("aborted")); }
    void complete(const QJsonObject& payload, int status = 200)
    {
        m_payload = QJsonDocument(QJsonObject{{QStringLiteral("code"), 0},
            {QStringLiteral("message"), QStringLiteral("ok")},
            {QStringLiteral("payload"), payload}}).toJson(QJsonDocument::Compact);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        setFinished(true);
        emit readyRead();
        emit finished();
    }

protected:
    qint64 readData(char* data, qint64 maxSize) override
    {
        if (m_offset >= m_payload.size()) return -1;
        const qint64 count = qMin(maxSize, m_payload.size() - m_offset);
        std::memcpy(data, m_payload.constData() + m_offset, static_cast<size_t>(count));
        m_offset += count;
        return count;
    }

private:
    QByteArray m_payload;
    qint64 m_offset = 0;
};

class TagNetwork final : public QNetworkAccessManager
{
public:
    QList<QNetworkRequest> requests;
    QList<QByteArray> bodies;
    QList<TagReply*> replies;

protected:
    QNetworkReply* createRequest(Operation operation, const QNetworkRequest& request,
                                 QIODevice* outgoingData) override
    {
        requests.append(request);
        bodies.append(outgoingData ? outgoingData->readAll() : QByteArray{});
        auto* reply = new TagReply(operation, request, this);
        replies.append(reply);
        return reply;
    }
};

namespace
{
MusicTagRuntimeContext contextFor(const QStringList& roles)
{
    return {
        [roles]() {
            AccountSessionSnapshot account;
            account.serverId = QStringLiteral("server-a");
            account.userId = QStringLiteral("account-a");
            account.roles = roles;
            account.state = AccountSessionState::SignedIn;
            return account;
        },
        []() { return LanRequestContext{QStringLiteral("server-a"),
            QByteArrayLiteral("secret-token"), QByteArray(32, '\x31')}; },
        []() { return QUrl(QStringLiteral("https://127.0.0.1:9443")); }
    };
}

QJsonObject proposal(const QString& id, const QString& state = QStringLiteral("pending"))
{
    return {{QStringLiteral("proposalId"), id},
            {QStringLiteral("uploadId"), QStringLiteral("upl-1")},
            {QStringLiteral("proposerAccountId"), QStringLiteral("account-a")},
            {QStringLiteral("enteredTitle"), QStringLiteral("Jazz")},
            {QStringLiteral("requestedProminence"), QStringLiteral("primary")},
            {QStringLiteral("state"), state},
            {QStringLiteral("resolvedTagKey"), QStringLiteral("jazz")}};
}
}

class MusicTagRuntimeTest final : public QObject
{
    Q_OBJECT

private slots:
    void clearsModerationDataAndIgnoresReplyAfterAccountChange()
    {
        TagNetwork network;
        AccountSessionSnapshot account;
        account.serverId = QStringLiteral("server-a");
        account.userId = QStringLiteral("admin-a");
        account.roles = {QStringLiteral("admin")};
        account.state = AccountSessionState::SignedIn;
        auto context = contextFor({QStringLiteral("admin")});
        context.account = [&account]() { return account; };
        MusicTagRuntime runtime(context, &network);
        runtime.loadPendingProposals();
        network.replies.last()->complete({{QStringLiteral("proposals"),
            QJsonArray{proposal(QStringLiteral("private-1"))}}});
        QCOMPARE(runtime.snapshot().pendingProposals.size(), 1);
        runtime.loadPendingProposals();
        auto* late = network.replies.last();
        account.userId = QStringLiteral("user-b");
        account.roles = {QStringLiteral("user")};
        runtime.loadPendingProposals();
        QVERIFY(!runtime.snapshot().canModerate);
        QVERIFY(runtime.snapshot().pendingProposals.isEmpty());
        const int requestCount = network.requests.size();
        late->complete({{QStringLiteral("proposals"),
            QJsonArray{proposal(QStringLiteral("private-late"))}}});
        QVERIFY(runtime.snapshot().pendingProposals.isEmpty());
        QCOMPARE(network.requests.size(), requestCount);
    }

    void mapsCanonicalAndProposalDtos()
    {
        TagNetwork network;
        MusicTagRuntime runtime(contextFor({QStringLiteral("user")}), &network);
        runtime.searchCanonical(QStringLiteral("ja"));
        QCOMPARE(network.requests.last().url().path(), QStringLiteral("/tags"));
        network.replies.last()->complete({{QStringLiteral("list"), QJsonArray{
            QJsonObject{{QStringLiteral("tag_key"), QStringLiteral("jazz")},
                        {QStringLiteral("title"), QStringLiteral("Jazz")}},
            QJsonObject{{QStringLiteral("tag_key"), QStringLiteral("rock")},
                        {QStringLiteral("title"), QStringLiteral("Rock")}}
        }}});
        QCOMPARE(runtime.snapshot().canonicalTags.size(), 1);
        QCOMPARE(runtime.snapshot().canonicalTags.first().tagKey, QStringLiteral("jazz"));

        runtime.loadUploadProposals(QStringLiteral("upl-1"));
        QCOMPARE(network.requests.last().url().path(),
                 QStringLiteral("/v1/uploads/upl-1/tag-proposals"));
        network.replies.last()->complete({{QStringLiteral("proposals"),
                                           QJsonArray{proposal(QStringLiteral("p-1"))}}});
        QCOMPARE(runtime.snapshot().uploadProposals.first().prominence,
                 MusicTagProminence::Primary);
    }

    void sendsSemanticCommandsWithoutCallerIdentity()
    {
        TagNetwork network;
        MusicTagRuntime runtime(contextFor({QStringLiteral("user")}), &network);
        runtime.submitUploadProposal(QStringLiteral("upl-1"), QStringLiteral("op-1"),
                                     QStringLiteral("Ambient"),
                                     MusicTagProminence::Secondary);
        const QJsonObject body = QJsonDocument::fromJson(network.bodies.last()).object();
        QCOMPARE(body.value(QStringLiteral("operationId")).toString(), QStringLiteral("op-1"));
        QCOMPARE(body.value(QStringLiteral("enteredTitle")).toString(), QStringLiteral("Ambient"));
        QVERIFY(!body.contains(QStringLiteral("actorId")));
        QVERIFY(!body.contains(QStringLiteral("reviewerId")));
    }

    void gatesModeratorCommandsByAccountRole()
    {
        TagNetwork userNetwork;
        MusicTagRuntime user(contextFor({QStringLiteral("user")}), &userNetwork);
        user.loadPendingProposals();
        QVERIFY(userNetwork.requests.isEmpty());
        QVERIFY(!user.snapshot().errorMessage.isEmpty());

        TagNetwork ownerNetwork;
        MusicTagRuntime owner(contextFor({QStringLiteral("owner")}), &ownerNetwork);
        owner.loadPendingProposals();
        QCOMPARE(ownerNetwork.requests.size(), 1);
        QCOMPARE(ownerNetwork.requests.last().url().path(),
                 QStringLiteral("/v1/admin/tag-proposals"));
        ownerNetwork.replies.last()->complete({{QStringLiteral("proposals"),
            QJsonArray{proposal(QStringLiteral("p-2"))}}});
        QVERIFY(owner.snapshot().canModerate);
        QCOMPARE(owner.snapshot().pendingProposals.size(), 1);
    }
};

QTEST_MAIN(MusicTagRuntimeTest)
#include "tst_musictagruntime.moc"
