#include "account_sync/accountsessionruntime.h"
#include "account_sync/userdatasyncruntime.h"
#include "account_sync/serveradministrationruntime.h"
#include "library_core/librarycore.h"
#include "library_core/libraryuserdatacoordinator.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QtTest>

#include <cstring>

class AcceptanceReply final : public QNetworkReply
{
public:
    AcceptanceReply(
        QNetworkAccessManager::Operation operation,
        const QNetworkRequest& request,
        QObject* parent)
        : QNetworkReply(parent)
    {
        setOperation(operation);
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    void abort() override {}

    void complete(int status, const QByteArray& payload)
    {
        m_payload = payload;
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

class AcceptanceNetwork final : public QNetworkAccessManager
{
public:
    QList<AcceptanceReply*> replies;

protected:
    QNetworkReply* createRequest(
        Operation operation,
        const QNetworkRequest& request,
        QIODevice* outgoingData) override
    {
        Q_UNUSED(outgoingData)
        auto* reply = new AcceptanceReply(operation, request, this);
        replies.append(reply);
        return reply;
    }
};

class AcceptanceConnection final : public ILanConnectionService
{
public:
    bool includeSecondServer = false;
    QList<LanServerCandidate> candidates() const override
    {
        LanServerCandidate candidate;
        candidate.serverId = QStringLiteral("server-a");
        candidate.addresses = {QUrl(QStringLiteral("https://127.0.0.1:9443"))};
        candidate.tlsRequired = true;
        QList<LanServerCandidate> result{candidate};
        if (includeSecondServer)
        {
            candidate.serverId = QStringLiteral("server-b");
            candidate.addresses = {QUrl(QStringLiteral("https://127.0.0.1:9444"))};
            result.append(candidate);
        }
        return result;
    }
    LanConnectionState state(const QString&) const override { return LanConnectionState::Online; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    LanRequestContext requestContext(const QString& serverId) const override
    {
        return {serverId, QByteArrayLiteral("device-token"), QByteArray(32, '\x31')};
    }
    QByteArray observedFingerprint(const QString&) const override { return {}; }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject*, std::function<void()>) override {}
};

namespace
{
QByteArray envelope(const QJsonObject& payload)
{
    return QJsonDocument(QJsonObject{
        {QStringLiteral("code"), 0},
        {QStringLiteral("message"), QStringLiteral("ok")},
        {QStringLiteral("payload"), payload}
    }).toJson(QJsonDocument::Compact);
}

RemoteCatalogEntry remoteTrack()
{
    RemoteCatalogEntry entry;
    entry.mediaId = QStringLiteral("track-a");
    entry.versionTag = QStringLiteral("v1");
    entry.title = QStringLiteral("Track A");
    entry.streamUrl = QUrl(QStringLiteral("https://127.0.0.1/media/track-a"));
    return entry;
}

void signIn(AccountSessionRuntime& account, AcceptanceNetwork& network,
            const QString& role, const QString& serverId = QStringLiteral("server-a"),
            const QString& userId = QStringLiteral("user-a"))
{
    account.login(serverId, userId, QStringLiteral("test-password"), false);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    network.replies.constLast()->complete(200, envelope({
        {QStringLiteral("accessToken"), QStringLiteral("test-access")},
        {QStringLiteral("refreshToken"), QStringLiteral("test-refresh")},
        {QStringLiteral("accessExpiresAtMs"), now + 3600000},
        {QStringLiteral("refreshExpiresAtMs"), now + 86400000},
        {QStringLiteral("userId"), userId},
        {QStringLiteral("username"), userId},
        {QStringLiteral("displayName"), userId},
        {QStringLiteral("roles"), QJsonArray{role}}
    }));
}
}

class AccountSyncEndToEndTest final : public QObject
{
    Q_OBJECT

private slots:
    void replaysPersistedFavoriteAfterRestart();
    void ordinaryAccountCannotSendAdministrationRequests();
    void logoutClearsAdministrationAndIgnoresLateResponses();
    void administrationFollowsCurrentServerAndStopsAfterDenial();
    void signedInAdministratorCanCreateUserWithoutBootstrapProbe();
};

void AccountSyncEndToEndTest::signedInAdministratorCanCreateUserWithoutBootstrapProbe()
{
    AcceptanceConnection connections;
    AcceptanceNetwork sessionNetwork;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &sessionNetwork, nullptr);
    signIn(account, sessionNetwork, QStringLiteral("admin"));
    AcceptanceNetwork network;
    ServerAdministrationRuntime administration(&connections, &account, &network, nullptr);
    administration.loadBootstrapStatus(QStringLiteral("server-a"));
    QCOMPARE(network.replies.last()->url().path(), QStringLiteral("/v1/admin/status"));
    network.replies.last()->complete(200, envelope({
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("users"), QStringLiteral("user-create")}}
    }));
    QVERIFY(administration.snapshot().initialized);
    administration.createUser(QStringLiteral("new-user"), QStringLiteral("New User"), QStringLiteral("new-user-secret"));
    QCOMPARE(network.replies.last()->url().path(), QStringLiteral("/v1/admin/users"));
    network.replies.last()->complete(201, envelope({{QStringLiteral("user"), QJsonObject{}}}));
    QCOMPARE(network.replies.last()->url().path(), QStringLiteral("/v1/admin/users"));
    network.replies.last()->complete(200, envelope({{QStringLiteral("users"), QJsonArray{
        QJsonObject{{QStringLiteral("userId"), QStringLiteral("new-id")},
                    {QStringLiteral("username"), QStringLiteral("new-user")},
                    {QStringLiteral("displayName"), QStringLiteral("New User")},
                    {QStringLiteral("roles"), QJsonArray{QStringLiteral("user")}}}
    }}}));
    QCOMPARE(administration.snapshot().users.size(), 1);
    QCOMPARE(administration.snapshot().users.first().username, QStringLiteral("new-user"));
}

void AccountSyncEndToEndTest::ordinaryAccountCannotSendAdministrationRequests()
{
    AcceptanceConnection connections;
    AcceptanceNetwork sessionNetwork;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &sessionNetwork, nullptr);
    signIn(account, sessionNetwork, QStringLiteral("user"));
    AcceptanceNetwork network;
    ServerAdministrationRuntime administration(&connections, &account, &network, nullptr);
    QVERIFY(!administration.snapshot().authorized);
    administration.loadUsers();
    administration.loadDevices();
    administration.loadPendingUploads();
    QCOMPARE(network.replies.size(), 0);
    QVERIFY(!administration.snapshot().errorMessage.isEmpty());
}

void AccountSyncEndToEndTest::logoutClearsAdministrationAndIgnoresLateResponses()
{
    AcceptanceConnection connections;
    AcceptanceNetwork sessionNetwork;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &sessionNetwork, nullptr);
    signIn(account, sessionNetwork, QStringLiteral("owner"));
    AcceptanceNetwork network;
    ServerAdministrationRuntime administration(&connections, &account, &network, nullptr);
    QVERIFY(administration.snapshot().authorized);
    administration.loadUsers();
    network.replies.last()->complete(200, envelope({{QStringLiteral("users"), QJsonArray{
        QJsonObject{{QStringLiteral("userId"), QStringLiteral("private-user")},
                    {QStringLiteral("username"), QStringLiteral("private-name")}}
    }}}));
    QCOMPARE(administration.snapshot().users.size(), 1);
    administration.loadDevices();
    auto* late = network.replies.last();
    account.logout();
    QVERIFY(!administration.snapshot().authorized);
    QVERIFY(administration.snapshot().users.isEmpty());
    QVERIFY(administration.snapshot().capabilities.isEmpty());
    QVERIFY(!administration.snapshot().busy);
    late->complete(200, envelope({{QStringLiteral("devices"), QJsonArray{
        QJsonObject{{QStringLiteral("deviceId"), QStringLiteral("private-device")}}
    }}}));
    QVERIFY(administration.snapshot().devices.isEmpty());
    QVERIFY(administration.snapshot().users.isEmpty());
    QVERIFY(!administration.snapshot().authorized);
}

void AccountSyncEndToEndTest::administrationFollowsCurrentServerAndStopsAfterDenial()
{
    AcceptanceConnection connections;
    connections.includeSecondServer = true;
    AcceptanceNetwork sessionNetwork;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &sessionNetwork, nullptr);
    signIn(account, sessionNetwork, QStringLiteral("admin"));
    AcceptanceNetwork network;
    ServerAdministrationRuntime administration(&connections, &account, &network, nullptr);
    administration.loadUsers();
    auto* late = network.replies.last();
    signIn(account, sessionNetwork, QStringLiteral("admin"),
           QStringLiteral("server-b"), QStringLiteral("user-b"));
    QVERIFY(administration.snapshot().authorized);
    QCOMPARE(administration.snapshot().serverId, QStringLiteral("server-b"));
    late->complete(200, envelope({{QStringLiteral("users"), QJsonArray{
        QJsonObject{{QStringLiteral("userId"), QStringLiteral("old-server-user")}}
    }}}));
    QVERIFY(administration.snapshot().users.isEmpty());
    administration.loadDevices();
    QCOMPARE(network.replies.last()->url().port(), 9444);
    network.replies.last()->complete(403, envelope({}));
    QVERIFY(!administration.snapshot().authorized);
    const int requestCount = network.replies.size();
    administration.loadPendingUploads();
    QCOMPARE(network.replies.size(), requestCount);
}

void AccountSyncEndToEndTest::replaysPersistedFavoriteAfterRestart()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databasePath = temporary.filePath(QStringLiteral("library.db"));
    QString error;

    {
        LibraryCore library;
        LibraryOpenOptions options;
        options.databasePath = databasePath;
        QVERIFY(library.open(options).isReady());
        RemoteCatalogSnapshot catalog;
        catalog.serverId = QStringLiteral("server-a");
        catalog.displayName = QStringLiteral("Acceptance server");
        catalog.protocolVersion = 1;
        catalog.revision = 1;
        catalog.entries = {remoteTrack()};
        QVERIFY2(library.applyRemoteSnapshot(catalog, &error), qPrintable(error));
        LibraryUserDataCoordinator coordinator(
            &library, databasePath, QStringLiteral("user-a"));
        HostMediaTrack track;
        track.mediaId = QStringLiteral("track-a");
        QVERIFY2(coordinator.setFavorite(track, true, &error), qPrintable(error));
        QCOMPARE(coordinator.pendingCount(&error), 1);
    }

    LibraryCore reopenedLibrary;
    LibraryOpenOptions reopenOptions;
    reopenOptions.databasePath = databasePath;
    QVERIFY(reopenedLibrary.open(reopenOptions).isReady());
    LibraryUserDataCoordinator reopened(
        &reopenedLibrary, databasePath, QStringLiteral("user-a"));
    const QList<PendingUserMutation> pending = reopened.pendingMutations(10, &error);
    QCOMPARE(pending.size(), 1);
    QCOMPARE(reopenedLibrary.tracks(LibraryView::Favorites, &error).size(), 1);

    AcceptanceConnection connections;
    AcceptanceNetwork accountNetwork;
    auto credentials = std::make_unique<EphemeralAccountCredentialStore>();
    AccountSessionRuntime account(
        &connections, std::move(credentials), &accountNetwork, nullptr);
    account.login(QStringLiteral("server-a"), QStringLiteral("alice"),
                  QStringLiteral("secret"), false);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    accountNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("accessToken"), QStringLiteral("account-access")},
        {QStringLiteral("refreshToken"), QStringLiteral("account-refresh")},
        {QStringLiteral("accessExpiresAtMs"), now + 3600000},
        {QStringLiteral("refreshExpiresAtMs"), now + 86400000},
        {QStringLiteral("userId"), QStringLiteral("user-a")},
        {QStringLiteral("username"), QStringLiteral("alice")},
        {QStringLiteral("displayName"), QStringLiteral("Alice")},
        {QStringLiteral("roles"), QJsonArray{QStringLiteral("user")}}
    }));

    AcceptanceNetwork syncNetwork;
    UserDataSyncRuntime runtime(&account, &reopened, &syncNetwork, nullptr);
    runtime.synchronize();
    QCOMPARE(syncNetwork.replies.size(), 1);
    syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("results"), QJsonArray{QJsonObject{
            {QStringLiteral("mutationId"), pending.constFirst().mutationId},
            {QStringLiteral("revision"), 7},
            {QStringLiteral("duplicate"), false}
        }}}
    }));

    QCOMPARE(reopened.pendingCount(&error), 0);
    const QList<LibraryTrack> favorites = reopenedLibrary.tracks(
        LibraryView::Favorites, &error);
    QCOMPARE(favorites.size(), 1);
    QCOMPARE(favorites.constFirst().legacyId, QStringLiteral("track-a"));
}

QTEST_MAIN(AccountSyncEndToEndTest)
#include "tst_accountsynce2e.moc"
