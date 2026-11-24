#include "account_sync/accountsessionruntime.h"

#include <QDateTime>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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
    QList<QByteArray> bodies;

protected:
    QNetworkReply* createRequest(
        Operation operation,
        const QNetworkRequest& request,
        QIODevice* outgoingData) override
    {
        Q_UNUSED(operation)
        bodies.append(outgoingData ? outgoingData->readAll() : QByteArray{});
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
    bool paired = true;
    QStringList serverIds{QStringLiteral("server-a")};
    QByteArray deviceToken = QByteArrayLiteral("device-token");
    QList<std::pair<QPointer<QObject>, std::function<void()>>> observers;

    QList<LanServerCandidate> candidates() const override
    {
        QList<LanServerCandidate> result;
        for (const QString& serverId : serverIds)
        {
            LanServerCandidate candidate;
            candidate.serverId = serverId;
            candidate.addresses = {QUrl(QStringLiteral("https://127.0.0.1:9443"))};
            candidate.tlsRequired = true;
            result.append(candidate);
        }
        return result;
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
        if (!paired || !serverIds.contains(serverId)) return {};
        LanRequestContext context;
        context.serverId = serverId;
        context.bearerToken = deviceToken;
        context.certificateSha256 = QByteArray(32, '\x2a');
        return context;
    }
    QByteArray observedFingerprint(const QString&) const override { return {}; }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject* context, std::function<void()> callback) override
    {
        observers.append({context, std::move(callback)});
    }
    void notify()
    {
        for (const auto& observer : observers)
        {
            if (observer.first) observer.second();
        }
    }
};

namespace
{
AccountCredential rememberedCredential()
{
    AccountCredential credential;
    credential.serverId = QStringLiteral("server-a");
    credential.userId = QStringLiteral("user-a");
    credential.displayName = QStringLiteral("Alice");
    credential.refreshToken = QByteArrayLiteral("refresh-token");
    credential.refreshExpiresAtMs = QDateTime::currentMSecsSinceEpoch() + 86400000;
    return credential;
}

QByteArray sessionResponse(const QString& userId = QStringLiteral("user-a"))
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    return QJsonDocument(QJsonObject{
        {QStringLiteral("code"), 0},
        {QStringLiteral("payload"), QJsonObject{
            {QStringLiteral("userId"), userId},
            {QStringLiteral("username"), QStringLiteral("alice")},
            {QStringLiteral("displayName"), QStringLiteral("Alice")},
            {QStringLiteral("roles"), QJsonArray{QStringLiteral("user")}},
            {QStringLiteral("accessToken"), QStringLiteral("account-access")},
            {QStringLiteral("refreshToken"), QStringLiteral("rotated-refresh")},
            {QStringLiteral("accessExpiresAtMs"), now + 3600000},
            {QStringLiteral("refreshExpiresAtMs"), now + 86400000}
        }}
    }).toJson(QJsonDocument::Compact);
}
}

class AccountSessionRuntimeTest final : public QObject
{
    Q_OBJECT

private slots:
    void coalescesConcurrentRefreshRequests();
    void switchesFromDeviceBearerToAccountBearer();
    void logoutIgnoresPendingLogin();
    void logoutIgnoresPendingRefresh();
    void newLoginSupersedesPendingLogin();
    void switchingUserClearsIdentityAndRememberedCredential();
    void automaticallyRestoresWhenServerIsPaired();
    void automaticallyRestoresAlreadyAvailableServer();
    void automaticRestoreWaitsForAnUnambiguousServer();
    void manualLoginSuppressesAutomaticRestore();
    void logoutSuppressesAutomaticRestore();
    void signedOutAndAuthenticatingDoNotStartRefresh();
    void rejectedRefreshClearsCredential();
    void transientRefreshFailureCanRetry();
    void refreshCannotChangeUserIdentity();
    void replyCannotAdoptChangedDeviceIdentity();
    void observerCanCancelLoginBeforeItIsSent();
    void registrationRequiresPairingAndAdoptsNormalSession();
    void registrationCanRetryConflictAndIgnoresReplyAfterCancellation();
};

void AccountSessionRuntimeTest::registrationRequiresPairingAndAdoptsNormalSession()
{
    FakeLanConnectionService connections;
    connections.paired = false;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    auto* saved = store.get();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QVERIFY(!runtime.canRegister(QStringLiteral("server-a")));
    runtime.registerAccount(QStringLiteral("server-a"), QStringLiteral("alice"), {}, QStringLiteral("long-password"), true);
    QVERIFY(network.requests.isEmpty());
    connections.paired = true;
    QVERIFY(runtime.canRegister(QStringLiteral("server-a")));
    runtime.registerAccount(QStringLiteral("server-a"), QStringLiteral(" alice "), QStringLiteral(" Alice "),
                            QStringLiteral("long-password"), true);
    QCOMPARE(network.requests.size(), 1);
    QCOMPARE(network.requests.last().url().path(), QStringLiteral("/v1/session/register"));
    QCOMPARE(network.requests.last().rawHeader("Authorization"), QByteArrayLiteral("Bearer device-token"));
    const auto body = QJsonDocument::fromJson(network.bodies.last()).object();
    QCOMPARE(body.value(QStringLiteral("username")).toString(), QStringLiteral("alice"));
    QCOMPARE(body.value(QStringLiteral("displayName")).toString(), QStringLiteral("Alice"));
    QVERIFY(!body.contains(QStringLiteral("role")));
    QVERIFY(!runtime.canRegister(QStringLiteral("server-a")));
    runtime.registerAccount(QStringLiteral("server-a"), QStringLiteral("another"), {}, QStringLiteral("long-password"), false);
    QCOMPARE(network.requests.size(), 1);
    network.replies.last()->complete(sessionResponse(), 201);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedIn);
    QCOMPARE(runtime.snapshot().roles, QStringList{QStringLiteral("user")});
    QCOMPARE(runtime.accountRequestContext().bearerToken, QByteArrayLiteral("account-access"));
    QVERIFY(saved->load(QStringLiteral("server-a")));
    QVERIFY(!runtime.canRegister(QStringLiteral("server-a")));
}

void AccountSessionRuntimeTest::registrationCanRetryConflictAndIgnoresReplyAfterCancellation()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    AccountSessionRuntime runtime(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &network, nullptr);
    runtime.registerAccount(QStringLiteral("server-a"), QStringLiteral("alice"), {}, QStringLiteral("long-password"), false);
    network.replies.last()->complete(QByteArrayLiteral("{\"message\":\"username already exists\"}"), 409);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Failed);
    QVERIFY(runtime.snapshot().errorMessage.contains(QStringLiteral("用户名已存在")));
    QVERIFY(runtime.canRegister(QStringLiteral("server-a")));
    runtime.registerAccount(QStringLiteral("server-a"), QStringLiteral("bob"), {}, QStringLiteral("long-password"), false);
    auto* late = network.replies.last();
    runtime.logout();
    QVERIFY(late->aborted());
    late->complete(sessionResponse(QStringLiteral("bob")), 201);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedOut);
    QVERIFY(!runtime.accountRequestContext().isValid());
}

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

void AccountSessionRuntimeTest::logoutIgnoresPendingLogin()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    auto* saved = store.get();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    runtime.login(QStringLiteral("server-a"), QStringLiteral("alice"), QStringLiteral("secret"), true);
    PendingReply* pending = network.replies.constLast();

    runtime.logout();
    QVERIFY(pending->aborted());
    pending->complete(sessionResponse());
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedOut);
    QVERIFY(runtime.snapshot().userId.isEmpty());
    QVERIFY(!runtime.accountRequestContext().isValid());
    QVERIFY(!saved->load(QStringLiteral("server-a")));
}

void AccountSessionRuntimeTest::logoutIgnoresPendingRefresh()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    auto* saved = store.get();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QVERIFY(runtime.restore(QStringLiteral("server-a")));
    PendingReply* pending = network.replies.constLast();
    runtime.logout();
    pending->complete(sessionResponse());
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedOut);
    QVERIFY(!saved->load(QStringLiteral("server-a")));

    runtime.login(QStringLiteral("server-a"), QStringLiteral("bob"), QStringLiteral("secret"), false);
    network.replies.constLast()->complete(sessionResponse(QStringLiteral("user-b")));
    QCOMPARE(runtime.snapshot().userId, QStringLiteral("user-b"));
}

void AccountSessionRuntimeTest::newLoginSupersedesPendingLogin()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    AccountSessionRuntime runtime(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &network, nullptr);
    runtime.login(QStringLiteral("server-a"), QStringLiteral("alice"), QStringLiteral("secret"), false);
    PendingReply* oldLogin = network.replies.constLast();
    runtime.login(QStringLiteral("server-a"), QStringLiteral("bob"), QStringLiteral("secret"), false);
    QCOMPARE(network.requests.size(), 2);
    QVERIFY(oldLogin->aborted());
    oldLogin->complete(sessionResponse());
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Authenticating);
    network.replies.constLast()->complete(sessionResponse(QStringLiteral("user-b")));
    QCOMPARE(runtime.snapshot().userId, QStringLiteral("user-b"));
}

void AccountSessionRuntimeTest::switchingUserClearsIdentityAndRememberedCredential()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    auto* saved = store.get();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    runtime.login(QStringLiteral("server-a"), QStringLiteral("alice"), QStringLiteral("secret"), true);
    network.replies.constLast()->complete(sessionResponse());
    QVERIFY(saved->load(QStringLiteral("server-a")));

    runtime.login(QStringLiteral("server-a"), QStringLiteral("bob"), QStringLiteral("wrong"), false);
    QVERIFY(runtime.snapshot().userId.isEmpty());
    QVERIFY(runtime.snapshot().roles.isEmpty());
    QVERIFY(!runtime.accountRequestContext().isValid());
    QVERIFY(!saved->load(QStringLiteral("server-a")));
    network.replies.constLast()->complete(QByteArrayLiteral("{\"message\":\"invalid password\"}"), 401);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Failed);
    QVERIFY(runtime.snapshot().userId.isEmpty());
}

void AccountSessionRuntimeTest::automaticallyRestoresWhenServerIsPaired()
{
    FakeLanConnectionService connections;
    connections.paired = false;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    auto* saved = store.get();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QCoreApplication::processEvents();
    QCOMPARE(network.refreshRequestCount, 0);
    connections.paired = true;
    connections.notify();
    QCOMPARE(network.refreshRequestCount, 1);
    connections.notify();
    QCOMPARE(network.refreshRequestCount, 1);
    network.replies.constLast()->complete(sessionResponse());
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedIn);
    QCOMPARE(saved->load(QStringLiteral("server-a"))->refreshToken, QByteArrayLiteral("rotated-refresh"));
}

void AccountSessionRuntimeTest::automaticallyRestoresAlreadyAvailableServer()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QTRY_COMPARE(network.refreshRequestCount, 1);
    network.replies.constLast()->complete(sessionResponse());
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedIn);
}

void AccountSessionRuntimeTest::automaticRestoreWaitsForAnUnambiguousServer()
{
    FakeLanConnectionService connections;
    connections.serverIds.append(QStringLiteral("server-b"));
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QCoreApplication::processEvents();
    QCOMPARE(network.refreshRequestCount, 0);
    connections.serverIds.removeLast();
    connections.notify();
    QCOMPARE(network.refreshRequestCount, 1);
}

void AccountSessionRuntimeTest::manualLoginSuppressesAutomaticRestore()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    runtime.login(QStringLiteral("server-a"), QStringLiteral("bob"), QStringLiteral("secret"), false);
    connections.notify();
    QCoreApplication::processEvents();
    QCOMPARE(network.refreshRequestCount, 0);
    QCOMPARE(network.requests.size(), 1);
}

void AccountSessionRuntimeTest::logoutSuppressesAutomaticRestore()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    runtime.logout();
    connections.notify();
    QCoreApplication::processEvents();
    QCOMPARE(network.refreshRequestCount, 0);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedOut);
}

void AccountSessionRuntimeTest::signedOutAndAuthenticatingDoNotStartRefresh()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    AccountSessionRuntime runtime(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &network, nullptr);
    runtime.ensureAccessToken();
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedOut);
    runtime.login(QStringLiteral("server-a"), QStringLiteral("alice"), QStringLiteral("secret"), false);
    runtime.ensureAccessToken();
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Authenticating);
    QCOMPARE(network.refreshRequestCount, 0);
}

void AccountSessionRuntimeTest::rejectedRefreshClearsCredential()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    auto* saved = store.get();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QVERIFY(runtime.restore(QStringLiteral("server-a")));
    network.replies.constLast()->complete(QByteArrayLiteral("{\"message\":\"session revoked\"}"), 401);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Failed);
    QCOMPARE(runtime.snapshot().errorMessage, QStringLiteral("session revoked"));
    QVERIFY(runtime.snapshot().userId.isEmpty());
    QVERIFY(!saved->load(QStringLiteral("server-a")));
    runtime.ensureAccessToken();
    QCOMPARE(network.refreshRequestCount, 1);
}

void AccountSessionRuntimeTest::transientRefreshFailureCanRetry()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    auto* saved = store.get();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QVERIFY(runtime.restore(QStringLiteral("server-a")));
    network.replies.constLast()->complete(QByteArrayLiteral("{\"message\":\"temporarily unavailable\"}"), 503);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Failed);
    QVERIFY(saved->load(QStringLiteral("server-a")));
    runtime.ensureAccessToken();
    QCOMPARE(network.refreshRequestCount, 2);
    network.replies.constLast()->complete(sessionResponse());
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedIn);
}

void AccountSessionRuntimeTest::refreshCannotChangeUserIdentity()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    QVERIFY(store->save(rememberedCredential()));
    auto* saved = store.get();
    AccountSessionRuntime runtime(&connections, std::move(store), &network, nullptr);
    QVERIFY(runtime.restore(QStringLiteral("server-a")));
    network.replies.constLast()->complete(sessionResponse(QStringLiteral("other-user")));
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Failed);
    QVERIFY(runtime.snapshot().userId.isEmpty());
    QVERIFY(!saved->load(QStringLiteral("server-a")));
}

void AccountSessionRuntimeTest::replyCannotAdoptChangedDeviceIdentity()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    AccountSessionRuntime runtime(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &network, nullptr);
    runtime.login(QStringLiteral("server-a"), QStringLiteral("alice"), QStringLiteral("secret"), false);
    connections.deviceToken = QByteArrayLiteral("replacement-device-token");
    network.replies.constLast()->complete(sessionResponse());
    QCOMPARE(runtime.snapshot().state, AccountSessionState::Failed);
    QVERIFY(!runtime.accountRequestContext().isValid());
}

void AccountSessionRuntimeTest::observerCanCancelLoginBeforeItIsSent()
{
    FakeLanConnectionService connections;
    CountingNetworkAccessManager network;
    AccountSessionRuntime runtime(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &network, nullptr);
    runtime.observe(this, [&runtime]() {
        if (runtime.snapshot().state == AccountSessionState::Authenticating) runtime.logout();
    });
    runtime.login(QStringLiteral("server-a"), QStringLiteral("alice"), QStringLiteral("secret"), false);
    QCOMPARE(runtime.snapshot().state, AccountSessionState::SignedOut);
    QVERIFY(network.requests.isEmpty());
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
