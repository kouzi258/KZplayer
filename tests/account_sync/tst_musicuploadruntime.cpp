#include "account_sync/accountsessionruntime.h"
#include "account_sync/musicuploadruntime.h"

#include <QDateTime>
#include <QTcpServer>
#include <QTcpSocket>
#include <QNetworkProxy>
#include <QScopeGuard>
#include "task_core/transferlimits.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QTemporaryDir>
#include <QtTest>

#include <cstring>

class UploadReply final : public QNetworkReply
{
public:
    UploadReply(QNetworkAccessManager::Operation operation,
                const QNetworkRequest& request,
                QObject* parent)
        : QNetworkReply(parent)
    {
        setOperation(operation);
        setRequest(request);
        setUrl(request.url());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }

    void abort() override
    {
        m_aborted = true;
        setError(OperationCanceledError, QStringLiteral("aborted"));
        setFinished(true);
        emit finished();
    }

    bool aborted() const { return m_aborted; }

    void publishProgress(qint64 sent, qint64 total)
    {
        emit uploadProgress(sent, total);
    }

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
    bool m_aborted = false;
    QByteArray m_payload;
    qint64 m_offset = 0;
};

class UploadNetwork final : public QNetworkAccessManager
{
public:
    QList<QNetworkRequest> requests;
    QList<UploadReply*> replies;
    QList<QPointer<QIODevice>> outgoingDevices;

protected:
    QNetworkReply* createRequest(Operation operation,
                                 const QNetworkRequest& request,
                                 QIODevice* outgoingData) override
    {
        requests.append(request);
        outgoingDevices.append(outgoingData);
        auto* reply = new UploadReply(operation, request, this);
        replies.append(reply);
        return reply;
    }
};

class UploadTestConnections final : public ILanConnectionService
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

class CountingSource final : public QIODevice
{
public:
    explicit CountingSource(QByteArray data, QObject* parent = nullptr)
        : QIODevice(parent), m_data(std::move(data)) {}

    qint64 size() const override { return m_data.size(); }
    qint64 largestReadRequest() const { return m_largestReadRequest; }
    int readCalls() const { return m_readCalls; }

protected:
    qint64 readData(char* data, qint64 maxSize) override
    {
        m_largestReadRequest = qMax(m_largestReadRequest, maxSize);
        ++m_readCalls;
        if (m_offset >= m_data.size()) return -1;
        const qint64 count = qMin(maxSize, m_data.size() - m_offset);
        std::memcpy(data, m_data.constData() + m_offset,
                    static_cast<size_t>(count));
        m_offset += count;
        return count;
    }

    qint64 writeData(const char*, qint64) override { return -1; }

private:
    QByteArray m_data;
    qint64 m_offset = 0;
    qint64 m_largestReadRequest = 0;
    int m_readCalls = 0;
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

void signIn(AccountSessionRuntime& account, UploadNetwork& network)
{
    account.login(QStringLiteral("server-a"), QStringLiteral("alice"),
                  QStringLiteral("secret"), false);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    network.replies.constLast()->complete(200, envelope({
        {QStringLiteral("accessToken"), QStringLiteral("account-access")},
        {QStringLiteral("refreshToken"), QStringLiteral("account-refresh")},
        {QStringLiteral("accessExpiresAtMs"), now + 3600000},
        {QStringLiteral("refreshExpiresAtMs"), now + 86400000},
        {QStringLiteral("userId"), QStringLiteral("user-a")},
        {QStringLiteral("username"), QStringLiteral("alice")},
        {QStringLiteral("displayName"), QStringLiteral("Alice")},
        {QStringLiteral("roles"), QJsonArray{QStringLiteral("user")}}
    }));
}

QString createAudioFile(QTemporaryDir& directory, const QByteArray& data)
{
    const QString path = directory.filePath(QStringLiteral("large.mp3"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) return {};
    file.close();
    return path;
}
}

class MusicUploadRuntimeTest final : public QObject
{
    Q_OBJECT

private slots:
    void doesNotStartWithoutAccountSession();
    void streamsBoundedChunksAndKeepsProgressMonotonic();
    void cancellationAndSessionChangeCloseSources();
    void batchControlsAndHistory();
    void pacedDeviceStreamsToLocalSocket();
    void resumesConfirmedPartsAndSupportsLegacyServers();
};

void MusicUploadRuntimeTest::doesNotStartWithoutAccountSession()
{
    QTemporaryDir directory;
    const QString path = createAudioFile(directory, QByteArray(32, 'a'));
    UploadTestConnections connections;
    UploadNetwork accountNetwork;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &accountNetwork, nullptr);
    UploadNetwork uploadNetwork;
    MusicUploadRuntime runtime(&account, &uploadNetwork, {}, nullptr);

    const QString taskId = runtime.enqueue(path);
    QVERIFY(!taskId.isEmpty());
    QCOMPARE(uploadNetwork.requests.size(), 0);
    QCOMPARE(runtime.tasks().constLast().state, QStringLiteral("failed"));
    QCOMPARE(runtime.tasks().constLast().errorCode, QStringLiteral("account_required"));
}

void MusicUploadRuntimeTest::streamsBoundedChunksAndKeepsProgressMonotonic()
{
    QTemporaryDir directory;
    const QByteArray data(256 * 1024 + 17, 'b');
    const QString path = createAudioFile(directory, data);
    UploadTestConnections connections;
    UploadNetwork accountNetwork;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &accountNetwork, nullptr);
    signIn(account, accountNetwork);

    UploadNetwork uploadNetwork;
    QPointer<CountingSource> source;
    MusicUploadRuntime runtime(&account, &uploadNetwork,
        [&source, data](const QString&, QObject* parent) -> QIODevice* {
            source = new CountingSource(data, parent);
            return source;
        }, nullptr);
    const QString taskId = runtime.enqueue(path);
    QVERIFY(!taskId.isEmpty());
    QCOMPARE(uploadNetwork.requests.size(), 1);
    QCOMPARE(uploadNetwork.requests.constLast().url().path(), QStringLiteral("/upload"));
    QCOMPARE(uploadNetwork.requests.constLast().rawHeader("Authorization"),
             QByteArrayLiteral("Bearer account-access"));

    QByteArray sink(1024 * 1024, Qt::Uninitialized);
    qint64 uploadedBytes = 0;
    qint64 read = 0;
    while ((read = uploadNetwork.outgoingDevices.constLast()->read(
                sink.data(), sink.size())) > 0)
        uploadedBytes += read;
    QCOMPARE(uploadedBytes,
             uploadNetwork.requests.constLast()
                 .header(QNetworkRequest::ContentLengthHeader).toLongLong());
    QVERIFY(source);
    QVERIFY(source->readCalls() > 1);
    QVERIFY(source->largestReadRequest() <= 64 * 1024);

    uploadNetwork.replies.constLast()->publishProgress(200000, 300000);
    const qint64 firstProgress = runtime.tasks().constLast().sentBytes;
    uploadNetwork.replies.constLast()->publishProgress(100000, 300000);
    QVERIFY(runtime.tasks().constLast().sentBytes >= firstProgress);
    uploadNetwork.replies.constLast()->complete(200, envelope({
        {QStringLiteral("upload_id"), QStringLiteral("upl-1")},
        {QStringLiteral("size"), data.size()},
        {QStringLiteral("status"), QStringLiteral("pending_review")}
    }));
    QCOMPARE(runtime.tasks().constLast().state, QStringLiteral("pending_review"));
    QCOMPARE(runtime.tasks().constLast().sentBytes, qint64(data.size()));
}

void MusicUploadRuntimeTest::resumesConfirmedPartsAndSupportsLegacyServers()
{
    QTemporaryDir directory;
    constexpr qint64 part = 1024 * 1024;
    const auto path = createAudioFile(directory,QByteArray(part,'z')+"last bytes");
    UploadTestConnections connections;
    UploadNetwork auth, network;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(),&auth,nullptr);
    signIn(account,auth);
    QString id;
    {
        MusicUploadRuntime runtime(&account,&network,{},nullptr);
        runtime.setStorageDirectory(directory.path());
        id = runtime.enqueue(path);
        QCOMPARE(network.requests.last().url().path(),QString("/v1/uploads/parts"));
        QCOMPARE(network.requests.last().rawHeader("X-QtMusic-Offset"),QByteArray("0"));
        const auto body = network.outgoingDevices.last()->readAll();
        QVERIFY(body.contains(QByteArray(part,'z')));
        QVERIFY(!body.contains("last bytes"));
        network.replies.last()->complete(200,envelope({{"status","receiving"},
            {"received_bytes",part},{"upload_id","upl-1"}}));
        QCOMPARE(network.requests.size(),2);
        QCOMPARE(runtime.tasks().first().sentBytes,part);
        QVERIFY(runtime.control(id,"pause"));
    }
    MusicUploadRuntime runtime(&account,&network,{},nullptr);
    runtime.setStorageDirectory(directory.path());
    QCOMPARE(runtime.tasks().first().sentBytes,part);
    QVERIFY(runtime.control(id,"resume"));
    QTRY_COMPARE(network.requests.size(),3);
    QCOMPARE(network.requests.last().rawHeader("X-QtMusic-Offset"),QByteArray::number(part));
    QCOMPARE(network.requests.last().rawHeader("X-QtMusic-Transfer"),id.toUtf8());
    const auto tail = network.outgoingDevices.last()->readAll();
    QVERIFY(tail.contains("last bytes"));
    QVERIFY(tail.size() < 1024);
    network.replies.last()->complete(200,envelope({{"status","pending_review"},
        {"received_bytes",part+10},{"upload_id","upl-1"}}));
    QCOMPARE(runtime.tasks().first().state,QString("pending_review"));
    const auto legacy = runtime.enqueue(path);
    network.replies.last()->complete(404, {});
    QCOMPARE(network.requests.last().url().path(),QString("/upload"));
    QVERIFY(!network.requests.last().hasRawHeader("X-QtMusic-Transfer"));
    const auto complete = network.outgoingDevices.last()->readAll();
    QVERIFY(complete.contains(QByteArray(part,'z')+"last bytes"));
    runtime.cancel(legacy);
}

void MusicUploadRuntimeTest::pacedDeviceStreamsToLocalSocket()
{
    QTemporaryDir directory;
    const QByteArray bytes(192 * 1024,'m');
    const auto path = createAudioFile(directory,bytes);
    UploadTestConnections connections;
    UploadNetwork auth, network;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(),&auth,nullptr);
    signIn(account,auth);
    MusicUploadRuntime runtime(&account,&network,{},nullptr);
    TransferLimits::uploadKiB.store(512);
    const auto reset = qScopeGuard([]{ TransferLimits::uploadKiB.store(0); });
    const auto id = runtime.enqueue(path);
    QTcpServer receiver;
    QVERIFY(receiver.listen(QHostAddress::LocalHost));
    QNetworkAccessManager sender;
    sender.setProxy(QNetworkProxy::NoProxy);
    QNetworkRequest request(QUrl(QString("http://127.0.0.1:%1/upload").arg(receiver.serverPort())));
    const auto size = network.requests.last().header(QNetworkRequest::ContentLengthHeader).toLongLong();
    request.setHeader(QNetworkRequest::ContentLengthHeader,size);
    request.setAttribute(QNetworkRequest::DoNotBufferUploadDataAttribute,true);
    QElapsedTimer clock;
    clock.start();
    auto* reply = sender.post(request,network.outgoingDevices.last());
    QTRY_VERIFY_WITH_TIMEOUT(receiver.hasPendingConnections(),2000);
    auto* socket = receiver.nextPendingConnection();
    QByteArray received;
    auto drained = [&]() {
        received.append(socket->readAll());
        const auto header = received.indexOf("\r\n\r\n");
        return header >= 0 && received.size()-header-4 == size;
    };
    QTRY_VERIFY_WITH_TIMEOUT(drained(),5000);
    QVERIFY(clock.elapsed() >= 200);
    QVERIFY(received.contains(bytes));
    socket->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
    QTRY_VERIFY(reply->isFinished());
    QCOMPARE(reply->error(),QNetworkReply::NoError);
    runtime.cancel(id);
}

void MusicUploadRuntimeTest::batchControlsAndHistory()
{
    QTemporaryDir directory;
    const auto a = createAudioFile(directory,QByteArray(1024,'x'));
    const auto b = directory.filePath("second.flac");
    QVERIFY(QFile::copy(a,b));
    UploadTestConnections connections;
    UploadNetwork auth, network;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(),&auth,nullptr);
    signIn(account,auth);
    QString first, second;
    {
        MusicUploadRuntime runtime(&account,&network,{},nullptr);
        runtime.setStorageDirectory(directory.path());
        runtime.setConcurrency(1);
        runtime.enqueueFiles({a,b,a});
        QCOMPARE(runtime.tasks().size(),2);
        QCOMPARE(network.requests.size(),1);
        first = runtime.tasks()[0].taskId;
        second = runtime.tasks()[1].taskId;
        QCOMPARE(runtime.tasks()[1].state,QString("queued"));
        QVERIFY(runtime.control(first,"pause"));
        QTRY_COMPARE(network.requests.size(),2);
        QCOMPARE(runtime.tasks()[0].state,QString("paused"));
        network.replies.last()->complete(429,envelope({{"error_code","daily_quota"}}));
        QCOMPARE(runtime.tasks()[1].state,QString("failed"));
        QVERIFY(runtime.control(second,"retry"));
        QTRY_COMPARE(network.requests.size(),3);
    }
    MusicUploadRuntime runtime(&account,&network,{},nullptr);
    runtime.setStorageDirectory(directory.path());
    QCOMPARE(runtime.tasks().size(),2);
    QCOMPARE(runtime.tasks()[0].state,QString("paused"));
    QCOMPARE(runtime.tasks()[1].state,QString("paused"));
    QCOMPARE(network.requests.size(),3);
    QVERIFY(runtime.control(first,"resume"));
    QTRY_COMPARE(network.requests.size(),4);
    QVERIFY(runtime.control(second,"cancel"));
    QVERIFY(runtime.control(second,"clear"));
    QCOMPARE(runtime.tasks().size(),1);
    network.replies.last()->complete(200,envelope({{"upload_id","ok"},{"status","pending_review"}}));
    QCOMPARE(runtime.tasks().first().state,QString("pending_review"));
    QVERIFY(!runtime.control(first,"retry"));
}

void MusicUploadRuntimeTest::cancellationAndSessionChangeCloseSources()
{
    QTemporaryDir directory;
    const QByteArray data(128 * 1024, 'c');
    const QString path = createAudioFile(directory, data);
    UploadTestConnections connections;
    UploadNetwork accountNetwork;
    AccountSessionRuntime account(&connections,
        std::make_unique<EphemeralAccountCredentialStore>(), &accountNetwork, nullptr);
    signIn(account, accountNetwork);

    UploadNetwork uploadNetwork;
    QList<QPointer<CountingSource>> sources;
    MusicUploadRuntime runtime(&account, &uploadNetwork,
        [&sources, data](const QString&, QObject* parent) -> QIODevice* {
            auto* source = new CountingSource(data, parent);
            sources.append(source);
            return source;
        }, nullptr);

    const QString canceledId = runtime.enqueue(path);
    QVERIFY(sources.constLast()->isOpen());
    runtime.cancel(canceledId);
    QVERIFY(!sources.constLast()->isOpen());
    QVERIFY(uploadNetwork.replies.constLast()->aborted());
    QCOMPARE(runtime.tasks().constFirst().state, QStringLiteral("canceled"));

    const QString sessionTaskId = runtime.enqueue(path);
    QVERIFY(!sessionTaskId.isEmpty());
    QVERIFY(sources.constLast()->isOpen());
    account.logout();
    QVERIFY(!sources.constLast()->isOpen());
    QVERIFY(uploadNetwork.replies.constLast()->aborted());
    QCOMPARE(runtime.tasks().constLast().state, QStringLiteral("canceled"));
}

QTEST_MAIN(MusicUploadRuntimeTest)
#include "tst_musicuploadruntime.moc"
