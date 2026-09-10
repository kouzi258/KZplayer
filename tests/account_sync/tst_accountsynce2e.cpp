#include "account_sync/accountsessionruntime.h"
#include "account_sync/userdatasyncruntime.h"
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

RemoteCatalogEntry remoteTrack()
{
    RemoteCatalogEntry entry;
    entry.mediaId = QStringLiteral("track-a");
    entry.versionTag = QStringLiteral("v1");
    entry.title = QStringLiteral("Track A");
    entry.streamUrl = QUrl(QStringLiteral("https://127.0.0.1/media/track-a"));
    return entry;
}
}

class AccountSyncEndToEndTest final : public QObject
{
    Q_OBJECT

private slots:
    void replaysPersistedFavoriteAfterRestart();
};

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
