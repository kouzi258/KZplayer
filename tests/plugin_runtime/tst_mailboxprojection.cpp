#include "account_sync/accountsessionruntime.h"
#include "account_sync/userdatasyncruntime.h"
#include "library_core/librarycore.h"
#include "library_core/libraryuserdatacoordinator.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QTemporaryDir>
#include <QTest>

#include <cstring>

class ProjectionReply final : public QNetworkReply
{
public:
    ProjectionReply(QNetworkAccessManager::Operation operation,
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
    void complete(int status, QByteArray payload)
    {
        m_payload = std::move(payload);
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

class ProjectionNetwork final : public QNetworkAccessManager
{
public:
    QList<ProjectionReply*> replies;

protected:
    QNetworkReply* createRequest(Operation operation,
                                 const QNetworkRequest& request,
                                 QIODevice*) override
    {
        auto* reply = new ProjectionReply(operation, request, this);
        replies.append(reply);
        return reply;
    }
};

class ProjectionLanConnection final : public ILanConnectionService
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
    { return LanConnectionState::Online; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    LanRequestContext requestContext(const QString& serverId) const override
    { return {serverId, QByteArrayLiteral("device-token"), QByteArray(32, '\x31')}; }
    QByteArray observedFingerprint(const QString&) const override { return {}; }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject*, std::function<void()>) override {}
};

namespace
{
QByteArray loginEnvelope()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    return QJsonDocument(QJsonObject{
        {QStringLiteral("code"), 0},
        {QStringLiteral("message"), QStringLiteral("ok")},
        {QStringLiteral("payload"), QJsonObject{
            {QStringLiteral("accessToken"), QStringLiteral("access")},
            {QStringLiteral("refreshToken"), QStringLiteral("refresh")},
            {QStringLiteral("accessExpiresAtMs"), now + 3600000},
            {QStringLiteral("refreshExpiresAtMs"), now + 86400000},
            {QStringLiteral("userId"), QStringLiteral("user-a")},
            {QStringLiteral("username"), QStringLiteral("alice")},
            {QStringLiteral("displayName"), QStringLiteral("Alice")},
            {QStringLiteral("roles"), QJsonArray{QStringLiteral("user")}}
        }}
    }).toJson(QJsonDocument::Compact);
}
}

class MailboxProjectionTest final : public QObject
{
    Q_OBJECT

private slots:
    void derivesUnreadStateAndClearsItOnSignOut()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString databasePath = temporary.filePath(QStringLiteral("library.db"));
        LibraryCore library;
        LibraryOpenOptions options;
        options.databasePath = databasePath;
        QVERIFY(library.open(options).isReady());
        LibraryUserDataCoordinator coordinator(&library, databasePath);

        ProjectionLanConnection connections;
        ProjectionNetwork accountNetwork;
        ProjectionNetwork syncNetwork;
        auto credentials = std::make_unique<EphemeralAccountCredentialStore>();
        AccountSessionRuntime account(&connections, std::move(credentials),
                                      &accountNetwork, nullptr);
        UserDataSyncRuntime runtime(&account, &coordinator, &syncNetwork, nullptr);
        int observerCalls = 0;
        runtime.observe(this, [&observerCalls]() { ++observerCalls; });

        QCOMPARE(runtime.unreadInboxCount(), 0);
        account.login(QStringLiteral("server-a"), QStringLiteral("alice"),
                      QStringLiteral("secret"), false);
        accountNetwork.replies.constLast()->complete(200, loginEnvelope());
        QCOMPARE(coordinator.accountId(), QStringLiteral("user-a"));

        QString error;
        SyncedInboxMessage message{QStringLiteral("message-1"),
                                   QStringLiteral("user-a"),
                                   QStringLiteral("Upload result"),
                                   QStringLiteral("Accepted"),
                                   false, false, false, 5,
                                   QStringLiteral("upload_approved"),
                                   QStringLiteral("system"),
                                   QStringLiteral("2026-09-10T10:00:00Z")};
        QVERIFY(coordinator.replaceInboxMessages({message}, 5, &error));
        const QList<SyncedInboxMessage> stored = coordinator.inbox(&error);
        QCOMPARE(stored.size(), 1);
        QCOMPARE(stored.constFirst().category, QStringLiteral("upload_approved"));
        QCOMPARE(stored.constFirst().sender, QStringLiteral("system"));
        QCOMPARE(stored.constFirst().receivedAt,
                 QStringLiteral("2026-09-10T10:00:00Z"));
        runtime.synchronize();
        QCOMPARE(runtime.unreadInboxCount(), 1);

        QVERIFY(coordinator.replaceInboxMessages({message}, 5, &error));
        QCOMPARE(runtime.unreadInboxCount(), 1);
        QVERIFY(runtime.markInboxRead(message.messageId, &error));
        QCOMPARE(runtime.unreadInboxCount(), 0);

        message.messageId = QStringLiteral("message-2");
        message.read = false;
        message.archived = true;
        QVERIFY(coordinator.replaceInboxMessages({message}, 6, &error));
        QCOMPARE(runtime.unreadInboxCount(), 0);

        message.messageId = QStringLiteral("message-3");
        message.archived = false;
        QVERIFY(coordinator.replaceInboxMessages({message}, 7, &error));
        QCOMPARE(runtime.unreadInboxCount(), 1);
        const int callsBeforeLogout = observerCalls;
        account.logout();
        QCOMPARE(runtime.unreadInboxCount(), 0);
        QVERIFY(observerCalls > callsBeforeLogout);
    }
};

QTEST_MAIN(MailboxProjectionTest)
#include "tst_mailboxprojection.moc"
