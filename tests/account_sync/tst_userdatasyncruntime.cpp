#include "account_sync/accountsessionruntime.h"
#include "account_sync/userdatasyncruntime.h"
#include "library_core/librarycore.h"
#include "library_core/libraryuserdatacoordinator.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <QtTest>

#include <cstring>
#include <memory>

class ManualReply final : public QNetworkReply
{
public:
    ManualReply(QNetworkAccessManager::Operation operation,
                const QNetworkRequest& request,
                QObject* parent)
        : QNetworkReply(parent)
    {
        setOperation(operation);
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    bool aborted = false;
    void abort() override
    {
        aborted = true;
        setError(OperationCanceledError, QStringLiteral("aborted"));
    }
    void complete(int status, const QByteArray& payload)
    {
        // A successful response can already have been queued when cancellation occurs.
        setError(NoError, QString());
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
        std::memcpy(data, m_payload.constData() + m_offset,
                    static_cast<size_t>(count));
        m_offset += count;
        return count;
    }

private:
    QByteArray m_payload;
    qint64 m_offset = 0;
};

class ManualNetworkAccessManager final : public QNetworkAccessManager
{
public:
    QList<QNetworkRequest> requests;
    QList<ManualReply*> replies;
    QList<QByteArray> bodies;

protected:
    QNetworkReply* createRequest(
        Operation operation,
        const QNetworkRequest& request,
        QIODevice* outgoingData) override
    {
        bodies.append(outgoingData ? outgoingData->readAll() : QByteArray());
        requests.append(request);
        auto* reply = new ManualReply(operation, request, this);
        replies.append(reply);
        return reply;
    }
};

class SyncTestLanConnection final : public ILanConnectionService
{
public:
    bool paired = true;
    QList<std::pair<QPointer<QObject>, std::function<void()>>> observers;
    QList<LanServerCandidate> candidates() const override
    {
        LanServerCandidate candidate;
        candidate.serverId = QStringLiteral("server-a");
        candidate.addresses = {QUrl(QStringLiteral("https://127.0.0.1:9443"))};
        candidate.tlsRequired = true;
        return {candidate};
    }
    LanConnectionState state(const QString&) const override { return LanConnectionState::Online; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    LanRequestContext requestContext(const QString& serverId) const override
    {
        if (!paired) return {};
        return {serverId, QByteArrayLiteral("device-token"), QByteArray(32, '\x31')};
    }
    QByteArray observedFingerprint(const QString&) const override { return {}; }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject* context, std::function<void()> observer) override
    {
        observers.append({context, std::move(observer)});
    }
    void notify()
    {
        for (const auto& observer : observers)
            if (observer.first) observer.second();
    }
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

RemoteCatalogEntry remoteTrack(const QString& id)
{
    RemoteCatalogEntry entry;
    entry.mediaId = id;
    entry.versionTag = QStringLiteral("v1");
    entry.title = id;
    entry.streamUrl = QUrl(QStringLiteral("https://127.0.0.1/media/") + id);
    return entry;
}

QJsonObject sessionPayload(const QString& userId = QStringLiteral("user-a"),
                           qint64 accessLifetime = 3600000)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    return {
        {QStringLiteral("accessToken"), QStringLiteral("account-access")},
        {QStringLiteral("refreshToken"), QStringLiteral("account-refresh")},
        {QStringLiteral("accessExpiresAtMs"), now + accessLifetime},
        {QStringLiteral("refreshExpiresAtMs"), now + 86400000},
        {QStringLiteral("userId"), userId},
        {QStringLiteral("username"), userId},
        {QStringLiteral("displayName"), userId},
        {QStringLiteral("roles"), QJsonArray{QStringLiteral("user")}}
    };
}

QJsonObject messagePayload(const QString& id, bool archived = false)
{
    return {{QStringLiteral("messageId"), id},
            {QStringLiteral("subject"), id},
            {QStringLiteral("body"), QStringLiteral("Message body")},
            {QStringLiteral("sender"), QStringLiteral("system")},
            {QStringLiteral("receivedAt"), QStringLiteral("2026-10-15T00:00:00Z")},
            {QStringLiteral("isRead"), false},
            {QStringLiteral("isArchived"), archived}};
}

class SyncFixture
{
public:
    QTemporaryDir temporary;
    QString databasePath = temporary.filePath(QStringLiteral("library.db"));
    LibraryCore library;
    LibraryUserDataCoordinator coordinator{&library, databasePath, QStringLiteral("user-a")};
    SyncTestLanConnection connections;
    ManualNetworkAccessManager accountNetwork;
    AccountSessionRuntime account{&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &accountNetwork, nullptr};
    ManualNetworkAccessManager syncNetwork;
    std::unique_ptr<UserDataSyncRuntime> runtime;
    QString error;

    bool initialize(qint64 accessLifetime = 3600000)
    {
        LibraryOpenOptions options;
        options.databasePath = databasePath;
        if (!temporary.isValid() || !library.open(options).isReady()) return false;
        account.login(QStringLiteral("server-a"), QStringLiteral("alice"),
                      QStringLiteral("secret"), false);
        accountNetwork.replies.constLast()->complete(200, envelope(sessionPayload(
            QStringLiteral("user-a"), accessLifetime)));
        runtime = std::make_unique<UserDataSyncRuntime>(
            &account, &coordinator, &syncNetwork, nullptr);
        return account.snapshot().state == AccountSessionState::SignedIn;
    }

    SyncedInboxMessage cachedMessage(const QString& id) const
    {
        SyncedInboxMessage message;
        message.messageId = id;
        message.accountId = QStringLiteral("user-a");
        message.title = id;
        message.body = QStringLiteral("Cached body");
        return message;
    }

    void completeChanges()
    {
        syncNetwork.replies.constLast()->complete(200, envelope({
            {QStringLiteral("changes"), QJsonArray{}},
            {QStringLiteral("toRevision"), 10},
            {QStringLiteral("hasMore"), false}}));
    }

    QJsonArray uploadedMutations() const
    {
        return QJsonDocument::fromJson(syncNetwork.bodies.constLast()).object()
            .value(QStringLiteral("mutations")).toArray();
    }

    void acknowledgeUpload()
    {
        QJsonArray results;
        for (const auto& value : uploadedMutations())
            results.append(QJsonObject{
                {QStringLiteral("mutationId"), value.toObject().value(QStringLiteral("mutationId"))},
                {QStringLiteral("revision"), 10}});
        syncNetwork.replies.constLast()->complete(200, envelope({
            {QStringLiteral("results"), results}}));
    }
};
}

class UserDataSyncRuntimeTest final : public QObject
{
    Q_OBJECT

private slots:
    void preservesPendingMutationAcrossCursorReset();
    void accumulatesInboxPagesBeforeReplacingProjection();
    void releasesObserverBeforePluginUnloads();
    void rejectsRepeatedInboxCursorWithoutDiscardingCache();
    void ignoresRepliesFromPreviousAccount_data();
    void ignoresRepliesFromPreviousAccount();
    void preservesIdentityDuringRefreshAndRetriesRecoverableFailure();
    void uploadsAllMutationBatches();
    void rejectsInvalidAcknowledgements_data();
    void rejectsInvalidAcknowledgements();
    void supportsInboxActionsWhileSyncIsInFlight();
    void refreshesInboxPeriodicallyOnlyWhenSignedInAndIdle();
    void synchronizesImmediatelyAfterDelayedAutomaticRestore();
    void refreshesUnauthorizedRequestOnce_data();
    void refreshesUnauthorizedRequestOnce();
    void rejectedRefreshClearsAccountWithoutLooping();
    void logoutDuringUnauthorizedNotificationCancelsRecovery();
};

void UserDataSyncRuntimeTest::preservesPendingMutationAcrossCursorReset()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databasePath = temporary.filePath(QStringLiteral("library.db"));
    LibraryCore library;
    LibraryOpenOptions options;
    options.databasePath = databasePath;
    QVERIFY(library.open(options).isReady());
    QString error;
    RemoteCatalogSnapshot catalog;
    catalog.serverId = QStringLiteral("server-a");
    catalog.displayName = QStringLiteral("Test server");
    catalog.protocolVersion = 1;
    catalog.revision = 1;
    catalog.entries = {
        remoteTrack(QStringLiteral("track-a")),
        remoteTrack(QStringLiteral("track-b"))};
    QVERIFY(library.applyRemoteSnapshot(catalog, &error));

    LibraryUserDataCoordinator coordinator(
        &library, databasePath, QStringLiteral("user-a"));
    HostMediaTrack firstTrack;
    firstTrack.mediaId = QStringLiteral("track-a");
    QVERIFY2(coordinator.setFavorite(firstTrack, true, &error), qPrintable(error));

    SyncTestLanConnection connections;
    ManualNetworkAccessManager accountNetwork;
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
    QCOMPARE(account.snapshot().state, AccountSessionState::SignedIn);

    ManualNetworkAccessManager syncNetwork;
    UserDataSyncRuntime runtime(&account, &coordinator, &syncNetwork, nullptr);
    runtime.synchronize();
    QCOMPARE(syncNetwork.requests.size(), 1);
    QCOMPARE(syncNetwork.requests.constLast().url().path(),
             QStringLiteral("/v1/sync/mutations"));

    const QList<PendingUserMutation> firstBatch = coordinator.pendingMutations(10, &error);
    QCOMPARE(firstBatch.size(), 1);
    HostMediaTrack secondTrack;
    secondTrack.mediaId = QStringLiteral("track-b");
    QVERIFY(coordinator.setFavorite(secondTrack, true, &error));
    syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("results"), QJsonArray{QJsonObject{
            {QStringLiteral("mutationId"), firstBatch.constFirst().mutationId},
            {QStringLiteral("revision"), 4},
            {QStringLiteral("duplicate"), false}
        }}}
    }));

    QCOMPARE(syncNetwork.requests.constLast().url().path(),
             QStringLiteral("/v1/sync/mutations"));
    syncNetwork.replies.constLast()->complete(410, QByteArrayLiteral(
        R"({"code":410,"message":"cursor expired","payload":{}})"));
    QCOMPARE(syncNetwork.requests.constLast().url().path(),
             QStringLiteral("/v1/sync/bootstrap"));
    syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("revision"), 4},
        {QStringLiteral("favorites"), QJsonArray{}},
        {QStringLiteral("playlists"), QJsonArray{}},
        {QStringLiteral("playlistItems"), QJsonArray{}},
        {QStringLiteral("history"), QJsonArray{}},
        {QStringLiteral("inboxStates"), QJsonArray{}}
    }));

    const QList<PendingUserMutation> remaining = coordinator.pendingMutations(10, &error);
    QCOMPARE(remaining.size(), 1);
    const QList<LibraryTrack> favorites = library.tracks(LibraryView::Favorites, &error);
    QCOMPARE(favorites.size(), 1);
    QCOMPARE(favorites.constFirst().legacyId, QStringLiteral("track-b"));
    QCOMPARE(remaining.constFirst().entityId, favorites.constFirst().assetId);
    QCOMPARE(syncNetwork.requests.constLast().url().path(),
             QStringLiteral("/v1/sync/mutations"));
}

void UserDataSyncRuntimeTest::accumulatesInboxPagesBeforeReplacingProjection()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    QVERIFY(fixture.coordinator.replaceInboxMessages(
        {fixture.cachedMessage(QStringLiteral("cached"))}, 1, &fixture.error));
    fixture.runtime->synchronize();
    fixture.completeChanges();
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("items"), QJsonArray{messagePayload(QStringLiteral("new"))}},
        {QStringLiteral("hasMore"), true},
        {QStringLiteral("nextBefore"), QStringLiteral("opaque-page_2")},
        {QStringLiteral("revision"), 10}}));
    QCOMPARE(fixture.runtime->inbox().size(), 1);
    QCOMPARE(fixture.runtime->inbox().first().messageId, QStringLiteral("cached"));
    const QUrlQuery query(fixture.syncNetwork.requests.constLast().url());
    QCOMPARE(query.queryItemValue(QStringLiteral("before")), QStringLiteral("opaque-page_2"));
    QVERIFY(fixture.runtime->snapshot().synchronizing);
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("items"), QJsonArray{messagePayload(QStringLiteral("older"), true)}},
        {QStringLiteral("hasMore"), false},
        {QStringLiteral("revision"), 10}}));
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
    QVERIFY(fixture.runtime->snapshot().errorMessage.isEmpty());
    QCOMPARE(fixture.runtime->inbox().size(), 1);
    QCOMPARE(fixture.runtime->inbox().first().messageId, QStringLiteral("new"));
    QCOMPARE(fixture.runtime->archivedInbox().size(), 1);
    QCOMPARE(fixture.runtime->archivedInbox().first().messageId, QStringLiteral("older"));
    QCOMPARE(fixture.runtime->snapshot().unreadInboxCount, 1);
}

void UserDataSyncRuntimeTest::releasesObserverBeforePluginUnloads()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    std::weak_ptr<int> captured;
    {
        QObject page;
        auto token = std::make_shared<int>(0);
        captured = token;
        fixture.runtime->observe(&page, [token] { ++*token; });
        token.reset();
        QVERIFY(!captured.expired());
    }
    // A plugin's callback destructor must run before its library is unmapped,
    // even if the next sync notification never arrives.
    QVERIFY(captured.expired());
}

void UserDataSyncRuntimeTest::rejectsRepeatedInboxCursorWithoutDiscardingCache()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    QVERIFY(fixture.coordinator.replaceInboxMessages(
        {fixture.cachedMessage(QStringLiteral("cached"))}, 1, &fixture.error));
    fixture.runtime->synchronize();
    fixture.completeChanges();
    const QJsonObject page{
        {QStringLiteral("items"), QJsonArray{messagePayload(QStringLiteral("new"))}},
        {QStringLiteral("hasMore"), true},
        {QStringLiteral("nextBefore"), QStringLiteral("same-cursor")}};
    fixture.syncNetwork.replies.constLast()->complete(200, envelope(page));
    const int requests = fixture.syncNetwork.requests.size();
    fixture.syncNetwork.replies.constLast()->complete(200, envelope(page));
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
    QVERIFY(!fixture.runtime->snapshot().errorMessage.isEmpty());
    QCOMPARE(fixture.syncNetwork.requests.size(), requests);
    QCOMPARE(fixture.runtime->inbox().first().messageId, QStringLiteral("cached"));
}

void UserDataSyncRuntimeTest::ignoresRepliesFromPreviousAccount_data()
{
    QTest::addColumn<QString>("stage");
    QTest::newRow("upload") << QStringLiteral("upload");
    QTest::newRow("changes") << QStringLiteral("changes");
    QTest::newRow("bootstrap") << QStringLiteral("bootstrap");
    QTest::newRow("inbox") << QStringLiteral("inbox");
}

void UserDataSyncRuntimeTest::ignoresRepliesFromPreviousAccount()
{
    QFETCH(QString, stage);
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    QJsonObject stalePayload;
    if (stage == QStringLiteral("upload"))
    {
        auto message = fixture.cachedMessage(QStringLiteral("pending"));
        message.read = true;
        QVERIFY(fixture.coordinator.setInboxState(message, &fixture.error));
    }
    fixture.runtime->synchronize();
    if (stage == QStringLiteral("bootstrap"))
    {
        fixture.syncNetwork.replies.constLast()->complete(410,
            QByteArrayLiteral(R"({"message":"cursor expired","payload":{}})"));
        stalePayload = {{QStringLiteral("revision"), 999}};
    }
    else if (stage == QStringLiteral("inbox"))
    {
        fixture.completeChanges();
        stalePayload = {{QStringLiteral("items"),
            QJsonArray{messagePayload(QStringLiteral("private-user-a"))}}};
    }
    else if (stage == QStringLiteral("upload"))
    {
        stalePayload = {{QStringLiteral("results"), QJsonArray{QJsonObject{
            {QStringLiteral("mutationId"), fixture.uploadedMutations().first().toObject()
                .value(QStringLiteral("mutationId"))},
            {QStringLiteral("revision"), 999}}}}};
    }
    else
    {
        stalePayload = {{QStringLiteral("changes"), QJsonArray{}},
                        {QStringLiteral("toRevision"), 999}};
    }
    ManualReply* staleReply = fixture.syncNetwork.replies.constLast();
    fixture.account.logout();
    QVERIFY(staleReply->aborted);
    QVERIFY(fixture.runtime->snapshot().accountId.isEmpty());
    fixture.account.login(QStringLiteral("server-a"), QStringLiteral("bob"),
                          QStringLiteral("secret"), false);
    fixture.accountNetwork.replies.constLast()->complete(200,
        envelope(sessionPayload(QStringLiteral("user-b"))));
    QCOMPARE(fixture.runtime->snapshot().accountId, QStringLiteral("user-b"));
    const int requests = fixture.syncNetwork.requests.size();
    staleReply->complete(200, envelope(stalePayload));
    QCOMPARE(fixture.syncNetwork.requests.size(), requests);
    QVERIFY(fixture.runtime->snapshot().synchronizing);
    QVERIFY(fixture.runtime->snapshot().errorMessage.isEmpty());
    QCOMPARE(fixture.runtime->snapshot().cursor, 0);
    QVERIFY(fixture.runtime->inbox().isEmpty());
    fixture.completeChanges();
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("items"), QJsonArray{messagePayload(QStringLiteral("private-user-b"))}}}));
    QCOMPARE(fixture.runtime->inbox().size(), 1);
    QCOMPARE(fixture.runtime->inbox().first().accountId, QStringLiteral("user-b"));
    QCOMPARE(fixture.runtime->inbox().first().messageId, QStringLiteral("private-user-b"));
}

void UserDataSyncRuntimeTest::preservesIdentityDuringRefreshAndRetriesRecoverableFailure()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize(5000));
    QVERIFY(fixture.coordinator.replaceInboxMessages(
        {fixture.cachedMessage(QStringLiteral("cached"))}, 1, &fixture.error));
    fixture.runtime->synchronize();
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::Refreshing);
    QCOMPARE(fixture.runtime->snapshot().accountId, QStringLiteral("user-a"));
    QCOMPARE(fixture.runtime->inbox().size(), 1);
    QVERIFY(fixture.syncNetwork.requests.isEmpty());
    fixture.accountNetwork.replies.constLast()->complete(503,
        QByteArrayLiteral(R"({"message":"temporarily unavailable","payload":{}})"));
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::Failed);
    QCOMPARE(fixture.runtime->snapshot().accountId, QStringLiteral("user-a"));
    const int previousRequests = fixture.accountNetwork.requests.size();
    fixture.runtime->synchronize();
    QCOMPARE(fixture.accountNetwork.requests.size(), previousRequests + 1);
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::Refreshing);
    fixture.accountNetwork.replies.constLast()->complete(200, envelope(sessionPayload()));
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::SignedIn);
    QCOMPARE(fixture.syncNetwork.requests.size(), 1);
    QVERIFY(fixture.runtime->snapshot().synchronizing);
    fixture.completeChanges();
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("items"), QJsonArray{messagePayload(QStringLiteral("cached"))}}}));
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
    QVERIFY(fixture.runtime->snapshot().errorMessage.isEmpty());
}

void UserDataSyncRuntimeTest::uploadsAllMutationBatches()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    for (int index = 0; index < 205; ++index)
    {
        auto message = fixture.cachedMessage(QStringLiteral("message-%1").arg(index));
        message.read = true;
        QVERIFY2(fixture.coordinator.setInboxState(message, &fixture.error), qPrintable(fixture.error));
    }
    fixture.runtime->synchronize();
    for (int batchSize : {100, 100, 5})
    {
        QCOMPARE(fixture.syncNetwork.requests.constLast().url().path(),
                 QStringLiteral("/v1/sync/mutations"));
        QCOMPARE(fixture.uploadedMutations().size(), batchSize);
        fixture.acknowledgeUpload();
    }
    QCOMPARE(fixture.coordinator.pendingCount(), 0);
    QCOMPARE(fixture.syncNetwork.requests.size(), 4);
    QCOMPARE(fixture.syncNetwork.requests.constLast().url().path(),
             QStringLiteral("/v1/sync/changes"));
    fixture.completeChanges();
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("items"), QJsonArray{}}}));
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
}

void UserDataSyncRuntimeTest::rejectsInvalidAcknowledgements_data()
{
    QTest::addColumn<QString>("kind");
    for (const char* kind : {"missing", "duplicate", "unknown", "bad-revision"})
        QTest::newRow(kind) << QString::fromLatin1(kind);
}

void UserDataSyncRuntimeTest::rejectsInvalidAcknowledgements()
{
    QFETCH(QString, kind);
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    for (const auto& id : {QStringLiteral("first"), QStringLiteral("second")})
    {
        auto message = fixture.cachedMessage(id);
        message.read = true;
        QVERIFY(fixture.coordinator.setInboxState(message, &fixture.error));
    }
    fixture.runtime->synchronize();
    const auto mutations = fixture.uploadedMutations();
    QJsonObject first{{QStringLiteral("mutationId"), mutations.at(0).toObject().value(QStringLiteral("mutationId"))},
                      {QStringLiteral("revision"), 10}};
    QJsonObject second{{QStringLiteral("mutationId"), mutations.at(1).toObject().value(QStringLiteral("mutationId"))},
                       {QStringLiteral("revision"), 10}};
    if (kind == QStringLiteral("duplicate")) second = first;
    if (kind == QStringLiteral("unknown")) second.insert(QStringLiteral("mutationId"), QStringLiteral("unrequested"));
    if (kind == QStringLiteral("bad-revision")) second.insert(QStringLiteral("revision"), QStringLiteral("10"));
    QJsonArray results{first};
    if (kind != QStringLiteral("missing")) results.append(second);
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({{QStringLiteral("results"), results}}));
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
    QVERIFY(!fixture.runtime->snapshot().errorMessage.isEmpty());
    QCOMPARE(fixture.coordinator.pendingCount(), 2);
    QCOMPARE(fixture.syncNetwork.requests.size(), 1);
    fixture.runtime->synchronize();
    fixture.acknowledgeUpload();
    QCOMPARE(fixture.coordinator.pendingCount(), 0);
}

void UserDataSyncRuntimeTest::supportsInboxActionsWhileSyncIsInFlight()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    QVERIFY(fixture.coordinator.replaceInboxMessages({
        fixture.cachedMessage(QStringLiteral("first")),
        fixture.cachedMessage(QStringLiteral("second"))}, 1, &fixture.error));
    fixture.runtime->synchronize();
    fixture.completeChanges();
    QVERIFY(fixture.runtime->markAllInboxRead(&fixture.error));
    QCOMPARE(fixture.runtime->unreadInboxCount(), 0);
    const auto pending = fixture.coordinator.pendingMutations(10);
    QVERIFY(fixture.runtime->markAllInboxRead(&fixture.error));
    QCOMPARE(fixture.coordinator.pendingMutations(10).first().mutationId, pending.first().mutationId);
    QVERIFY(fixture.runtime->archiveInboxMessage(QStringLiteral("first"), &fixture.error));
    QCOMPARE(fixture.runtime->inbox().size(), 1);
    QCOMPARE(fixture.runtime->archivedInbox().size(), 1);
    QVERIFY(fixture.runtime->restoreInboxMessage(QStringLiteral("first"), &fixture.error));
    QCOMPARE(fixture.runtime->inbox().size(), 2);
    QVERIFY(fixture.runtime->archivedInbox().isEmpty());
    QVERIFY(fixture.runtime->deleteInboxMessage(QStringLiteral("second"), &fixture.error));
    QCOMPARE(fixture.runtime->inbox().size(), 1);
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("items"), QJsonArray{messagePayload(QStringLiteral("first")),
                                           messagePayload(QStringLiteral("second"))}}}));
    QCOMPARE(fixture.runtime->inbox().size(), 1);
    QVERIFY(fixture.runtime->inbox().first().read);
    QCOMPARE(fixture.runtime->unreadInboxCount(), 0);
    QCOMPARE(fixture.coordinator.pendingCount(), 2);
    QCOMPARE(fixture.syncNetwork.requests.constLast().url().path(), QStringLiteral("/v1/sync/mutations"));
    QVERIFY(!fixture.runtime->markInboxRead(QStringLiteral("missing"), &fixture.error));
    QVERIFY(!fixture.error.isEmpty());
}

void UserDataSyncRuntimeTest::refreshesInboxPeriodicallyOnlyWhenSignedInAndIdle()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    auto* timer = fixture.runtime->findChild<QTimer*>(QStringLiteral("inboxRefreshTimer"));
    QVERIFY(timer);
    QCOMPARE(timer->interval(), 60000);
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QCOMPARE(fixture.syncNetwork.requests.size(), 1);
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QCOMPARE(fixture.syncNetwork.requests.size(), 1);
    fixture.completeChanges();
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("items"), QJsonArray{}}}));
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
    QCOMPARE(fixture.syncNetwork.requests.size(), 2);
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QCOMPARE(fixture.syncNetwork.requests.size(), 3);
    fixture.account.logout();
    QVERIFY(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    QCOMPARE(fixture.syncNetwork.requests.size(), 3);
}

void UserDataSyncRuntimeTest::synchronizesImmediatelyAfterDelayedAutomaticRestore()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    LibraryCore library;
    LibraryOpenOptions options;
    options.databasePath = temporary.filePath(QStringLiteral("library.db"));
    QVERIFY(library.open(options).isReady());
    LibraryUserDataCoordinator coordinator(&library, options.databasePath);
    SyncTestLanConnection connections;
    connections.paired = false;
    ManualNetworkAccessManager accountNetwork;
    auto store = std::make_unique<EphemeralAccountCredentialStore>();
    AccountCredential remembered;
    remembered.serverId = QStringLiteral("server-a");
    remembered.userId = QStringLiteral("user-a");
    remembered.refreshToken = QByteArrayLiteral("saved-refresh-token");
    remembered.refreshExpiresAtMs = QDateTime::currentMSecsSinceEpoch() + 86400000;
    QVERIFY(store->save(remembered));
    AccountSessionRuntime account(&connections, std::move(store), &accountNetwork, nullptr);
    ManualNetworkAccessManager syncNetwork;
    UserDataSyncRuntime runtime(&account, &coordinator, &syncNetwork, nullptr);

    // Both startup callbacks run before the paired server becomes available.
    QCoreApplication::processEvents();
    QCOMPARE(account.snapshot().state, AccountSessionState::SignedOut);
    QVERIFY(accountNetwork.requests.isEmpty());
    QVERIFY(syncNetwork.requests.isEmpty());
    connections.paired = true;
    connections.notify();
    QCOMPARE(account.snapshot().state, AccountSessionState::Refreshing);
    QCOMPARE(accountNetwork.requests.size(), 1);
    QCOMPARE(accountNetwork.requests.first().url().path(), QStringLiteral("/v1/session/refresh"));
    QVERIFY(syncNetwork.requests.isEmpty());

    accountNetwork.replies.constLast()->complete(200, envelope(sessionPayload()));
    QCOMPARE(account.snapshot().state, AccountSessionState::SignedIn);
    QCOMPARE(runtime.snapshot().accountId, QStringLiteral("user-a"));
    // No timer or explicit synchronize() call is needed after restore succeeds.
    QCOMPARE(syncNetwork.requests.size(), 1);
    QCOMPARE(syncNetwork.requests.first().url().path(), QStringLiteral("/v1/sync/changes"));
    QVERIFY(runtime.snapshot().synchronizing);
}

void UserDataSyncRuntimeTest::refreshesUnauthorizedRequestOnce_data()
{
    QTest::addColumn<QString>("stage");
    QTest::addColumn<bool>("rejectAgain");
    for (const char* stage : {"upload", "changes", "bootstrap", "inbox"})
    {
        const QByteArray name(stage);
        QTest::newRow((name + "-recovered").constData()) << QString::fromLatin1(stage) << false;
        QTest::newRow((name + "-still-unauthorized").constData()) << QString::fromLatin1(stage) << true;
    }
}

void UserDataSyncRuntimeTest::refreshesUnauthorizedRequestOnce()
{
    QFETCH(QString, stage);
    QFETCH(bool, rejectAgain);
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    if (stage == QStringLiteral("upload"))
    {
        auto message = fixture.cachedMessage(QStringLiteral("pending"));
        message.read = true;
        QVERIFY(fixture.coordinator.setInboxState(message, &fixture.error));
    }
    fixture.runtime->synchronize();
    const auto reachStage = [&]() {
        if (stage == QStringLiteral("bootstrap"))
            fixture.syncNetwork.replies.constLast()->complete(410,
                QByteArrayLiteral(R"({"message":"cursor expired","payload":{}})"));
        else if (stage == QStringLiteral("inbox"))
            fixture.completeChanges();
    };
    reachStage();
    const QString rejectedPath = fixture.syncNetwork.requests.constLast().url().path();
    const int previousSyncRequests = fixture.syncNetwork.requests.size();
    fixture.syncNetwork.replies.constLast()->complete(401,
        QByteArrayLiteral(R"({"message":"access token rejected","payload":{}})"));
    // The access token has an hour left locally, so this requires a forced refresh.
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::Refreshing);
    QCOMPARE(fixture.accountNetwork.requests.size(), 2);
    QCOMPARE(fixture.accountNetwork.requests.constLast().url().path(),
             QStringLiteral("/v1/session/refresh"));
    QCOMPARE(fixture.runtime->snapshot().accountId, QStringLiteral("user-a"));
    QCOMPARE(fixture.syncNetwork.requests.size(), previousSyncRequests);
    if (stage == QStringLiteral("upload")) QCOMPARE(fixture.coordinator.pendingCount(), 1);

    // Refresh clicks and the pending startup callback cannot grant another retry.
    fixture.runtime->synchronize();
    QCoreApplication::processEvents();
    fixture.runtime->synchronize();
    QCOMPARE(fixture.accountNetwork.requests.size(), 2);
    QCOMPARE(fixture.syncNetwork.requests.size(), previousSyncRequests);

    QJsonObject refreshed = sessionPayload();
    refreshed.insert(QStringLiteral("accessToken"), QStringLiteral("renewed-access"));
    fixture.accountNetwork.replies.constLast()->complete(200, envelope(refreshed));
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::SignedIn);
    QVERIFY(fixture.runtime->snapshot().synchronizing);
    QCOMPARE(fixture.syncNetwork.requests.constLast().rawHeader(QByteArrayLiteral("Authorization")),
             QByteArrayLiteral("Bearer renewed-access"));
    reachStage();
    QCOMPARE(fixture.syncNetwork.requests.constLast().url().path(), rejectedPath);
    if (rejectAgain)
    {
        const int replayRequests = fixture.syncNetwork.requests.size();
        fixture.syncNetwork.replies.constLast()->complete(401,
            QByteArrayLiteral(R"({"message":"still unauthorized","payload":{}})"));
        QCoreApplication::processEvents();
        QCOMPARE(fixture.accountNetwork.requests.size(), 2);
        QCOMPARE(fixture.syncNetwork.requests.size(), replayRequests);
        QVERIFY(!fixture.runtime->snapshot().synchronizing);
        QCOMPARE(fixture.runtime->snapshot().errorMessage, QStringLiteral("still unauthorized"));
        if (stage == QStringLiteral("upload")) QCOMPARE(fixture.coordinator.pendingCount(), 1);
        return;
    }

    if (stage == QStringLiteral("upload")) fixture.acknowledgeUpload();
    else if (stage == QStringLiteral("bootstrap"))
        fixture.syncNetwork.replies.constLast()->complete(200, envelope({
            {QStringLiteral("revision"), 10},
            {QStringLiteral("favorites"), QJsonArray{}},
            {QStringLiteral("playlists"), QJsonArray{}},
            {QStringLiteral("playlistItems"), QJsonArray{}},
            {QStringLiteral("history"), QJsonArray{}},
            {QStringLiteral("inboxStates"), QJsonArray{}}}));
    if (stage != QStringLiteral("inbox")) fixture.completeChanges();
    fixture.syncNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("items"), QJsonArray{messagePayload(QStringLiteral("recovered"))}}}));
    QCOMPARE(fixture.accountNetwork.requests.size(), 2);
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
    QVERIFY(fixture.runtime->snapshot().errorMessage.isEmpty());
    QCOMPARE(fixture.coordinator.pendingCount(), 0);
    QCOMPARE(fixture.runtime->inbox().size(), 1);
    QCOMPARE(fixture.runtime->inbox().first().messageId, QStringLiteral("recovered"));
}

void UserDataSyncRuntimeTest::rejectedRefreshClearsAccountWithoutLooping()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    auto pending = fixture.cachedMessage(QStringLiteral("pending"));
    pending.read = true;
    QVERIFY(fixture.coordinator.setInboxState(pending, &fixture.error));
    fixture.runtime->synchronize();
    fixture.syncNetwork.replies.constLast()->complete(401,
        QByteArrayLiteral(R"({"message":"access rejected","payload":{}})"));
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::Refreshing);
    fixture.accountNetwork.replies.constLast()->complete(401,
        QByteArrayLiteral(R"({"message":"session revoked","payload":{}})"));
    QCoreApplication::processEvents();
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::Failed);
    QVERIFY(fixture.account.snapshot().userId.isEmpty());
    QVERIFY(fixture.runtime->snapshot().accountId.isEmpty());
    QVERIFY(fixture.runtime->inbox().isEmpty());
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
    QVERIFY(!fixture.account.accountRequestContext().isValid());
    fixture.runtime->synchronize();
    QCOMPARE(fixture.accountNetwork.requests.size(), 2);
    QCOMPARE(fixture.syncNetwork.requests.size(), 1);
    LibraryUserSyncStore store(fixture.databasePath);
    QCOMPARE(store.pendingCount(QStringLiteral("user-a")), 1);
}

void UserDataSyncRuntimeTest::logoutDuringUnauthorizedNotificationCancelsRecovery()
{
    SyncFixture fixture;
    QVERIFY(fixture.initialize());
    fixture.runtime->synchronize();
    bool loggedOut = false;
    fixture.runtime->observe(this, [&]() {
        if (!loggedOut && !fixture.runtime->snapshot().errorMessage.isEmpty())
        {
            loggedOut = true;
            fixture.account.logout();
        }
    });
    fixture.syncNetwork.replies.constLast()->complete(401,
        QByteArrayLiteral(R"({"message":"access rejected","payload":{}})"));
    QVERIFY(loggedOut);
    QCOMPARE(fixture.account.snapshot().state, AccountSessionState::SignedOut);
    QVERIFY(fixture.runtime->snapshot().accountId.isEmpty());
    QVERIFY(!fixture.runtime->snapshot().synchronizing);
    for (const auto& request : fixture.accountNetwork.requests)
        QVERIFY(request.url().path() != QStringLiteral("/v1/session/refresh"));
    QCOMPARE(fixture.syncNetwork.requests.size(), 1);
}

QTEST_MAIN(UserDataSyncRuntimeTest)
#include "tst_userdatasyncruntime.moc"
