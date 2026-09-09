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
#include <QtTest>

#include <cstring>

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

    void abort() override { setError(OperationCanceledError, QStringLiteral("aborted")); }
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

protected:
    QNetworkReply* createRequest(
        Operation operation,
        const QNetworkRequest& request,
        QIODevice* outgoingData) override
    {
        Q_UNUSED(outgoingData)
        requests.append(request);
        auto* reply = new ManualReply(operation, request, this);
        replies.append(reply);
        return reply;
    }
};

class SyncTestLanConnection final : public ILanConnectionService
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

RemoteCatalogEntry remoteTrack(const QString& id)
{
    RemoteCatalogEntry entry;
    entry.mediaId = id;
    entry.versionTag = QStringLiteral("v1");
    entry.title = id;
    entry.streamUrl = QUrl(QStringLiteral("https://127.0.0.1/media/") + id);
    return entry;
}
}

class UserDataSyncRuntimeTest final : public QObject
{
    Q_OBJECT

private slots:
    void preservesPendingMutationAcrossCursorReset();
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
             QStringLiteral("/v1/sync/changes"));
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

QTEST_MAIN(UserDataSyncRuntimeTest)
#include "tst_userdatasyncruntime.moc"
