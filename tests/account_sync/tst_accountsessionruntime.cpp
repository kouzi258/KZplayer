#include "account_sync/accountsessionruntime.h"

#include <QDateTime>
#include <QIODevice>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QtTest>

#include <cstring>

class PendingReply final : public QNetworkReply
{
public:
    PendingReply(const QNetworkRequest& request, QObject* parent)
        : QNetworkReply(parent)
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::PostOperation);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    void abort() override { m_aborted = true; }
    bool aborted() const { return m_aborted; }

    void complete(const QByteArray& payload, int status = 200)
    {
        m_payload = payload;
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        setHeader(QNetworkRequest::ContentLengthHeader, m_payload.size());
        setFinished(true);
        emit readyRead();
        emit finished();
    }

protected:
    qint64 readData(char* data, qint64 maxSize) override
    {
        if (m_offset >= m_payload.size())
        {
            return -1;
        }
        const qint64 count = qMin(maxSize, m_payload.size() - m_offset);
        std::memcpy(data, m_payload.constData() + m_offset,
                    static_cast<size_t>(count));
        m_offset += count;
        return count;
    }

private:
    bool m_aborted = false;
    QByteArray m_payload;
    qint64 m_offset = 0;
};

class CountingNetworkAccessManager final : public QNetworkAccessManager
{
public:
    int refreshRequestCount = 0;
    QList<PendingReply*> replies;
    QList<QNetworkRequest> requests;

protected:
    QNetworkReply* createRequest(
        Operation operation,
        const QNetworkRequest& request,
        QIODevice* outgoingData) override
    {
        Q_UNUSED(operation)
        Q_UNUSED(outgoingData)
        if (request.url().path() == QStringLiteral("/v1/session/refresh"))
        {
            ++refreshRequestCount;
        }
        requests.append(request);
        auto* reply = new PendingReply(request, this);
        replies.append(reply);
        return reply;
    }
};

class FakeLanConnectionService final : public ILanConnectionService
{
public:
    QList<LanServerCandidate> candidates() const override
    {
        LanServerCandidate candidate;
        candidate.serverId = QStringLiteral("server-a");
        candidate.addresses = {QUrl(QStringLiteral("https://127.0.0.1:9443"))};
        candidate.tlsRequired = true;
        return {candidate};
    }
    LanConnectionState state(const QString&) const override
    {
        return LanConnectionState::Online;
    }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    LanRequestContext requestContext(const QString& serverId) const override
    {
        LanRequestContext context;
        context.serverId = serverId;
        context.bearerToken = QByteArrayLiteral("device-token");
        context.certificateSha256 = QByteArray(32, '\x2a');
        return context;
    }
    QByteArray observedFingerprint(const QString&) const override { return {}; }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject*, std::function<void()>) override {}
};

class AccountSessionRuntimeTest final : public QObject
{
    Q_OBJECT

private slots:
    void coalescesConcurrentRefreshRequests();
    void switchesFromDeviceBearerToAccountBearer();
};

void AccountSessionRuntimeTest::coalescesConcurrentRefreshRequests()
{
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    AccountCredential credential;
    credential.serverId = QStringLiteral("server-a");
    credential.userId = QStringLiteral("user-a");
    credential.refreshToken = QByteArrayLiteral("refresh-token");
    credential.refreshExpiresAtMs = QDateTime::currentMSecsSinceEpoch() + 86400000;
    QVERIFY(store->save(credential));

    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QVERIFY(runtime.restore(QStringLiteral("server-a")));
    runtime.ensureAccessToken();
    runtime.ensureAccessToken();

    QCOMPARE(network.refreshRequestCount, 1);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Refreshing);
}

void AccountSessionRuntimeTest::switchesFromDeviceBearerToAccountBearer()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);

    runtime.login(QStringLiteral("server-a"), QStringLiteral("alice"),
                  QStringLiteral("secret"), false);
    QCOMPARE(network.requests.size(), 1);
    QCOMPARE(network.requests.constLast().url().path(),
             QStringLiteral("/v1/session/login"));
    QCOMPARE(network.requests.constLast().rawHeader("Authorization"),
             QByteArrayLiteral("Bearer device-token"));

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QByteArray response = QStringLiteral(R"({
        "code": 0,
        "message": "ok",
        "payload": {
            "accessToken": "account-access",
            "refreshToken": "account-refresh",
            "accessExpiresAtMs": %1,
            "refreshExpiresAtMs": %2,
            "userId": "user-a",
            "username": "alice",
            "displayName": "Alice",
            "roles": ["user"],
            "deviceId": "device-a"
        }
    })").arg(now + 3600000).arg(now + 86400000).toUtf8();
    network.replies.constLast()->complete(response);

    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedIn);
    QCOMPARE(runtime.snapshot().userId, QStringLiteral("user-a"));
    const LanRequestContext accountContext = runtime.accountRequestContext();
    QCOMPARE(accountContext.bearerToken, QByteArrayLiteral("account-access"));
    QCOMPARE(connections.requestContext(QStringLiteral("server-a")).bearerToken,
             QByteArrayLiteral("device-token"));

    runtime.logout();
    QCOMPARE(network.requests.size(), 2);
    QCOMPARE(network.requests.constLast().url().path(),
             QStringLiteral("/v1/session/logout"));
    QCOMPARE(network.requests.constLast().rawHeader("Authorization"),
             QByteArrayLiteral("Bearer account-access"));
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedOut);
}

QTEST_MAIN(AccountSessionRuntimeTest)
#include "tst_accountsessionruntime.moc"
