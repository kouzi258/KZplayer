#include "interface/ILanConnectionService.h"
#include "lan_connection/ilanrepresentationclient.h"
#include "lan_connection/lanrepresentationclient.h"
#include "mediasourceresolver.h"

#include <QSignalSpy>
#include <QtTest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonDocument>
#include <QJsonObject>

class FakeProbe final : public IHttpMediaProbe
{
    Q_OBJECT
public:
    HttpProbeRequest lastRequest;
    void probe(quint64 sessionId, const HttpProbeRequest& request) override
    {
        lastRequest = request;
        emit probeSucceeded(sessionId,
                            HttpMediaDescription{
                                request.url,
                                QStringLiteral("audio/mp4"),
                                42,
                                true,
                                QStringLiteral("\"aac-v1\""),
                                {},
                                false});
    }
    void cancelBefore(quint64) override {}
};

class FakeRepresentationClient final : public ILanRepresentationClient
{
    Q_OBJECT
public:
    int calls = 0;
    QString actualProfile = QStringLiteral("high");
    bool reject = false;
    void prepare(quint64 sessionId,
                 const PlaybackQueueItem&,
                 const LanRequestContext&) override
    {
        ++calls;
        if (reject) { emit failed(sessionId, QStringLiteral("FFmpeg unavailable")); return; }
        emit selected(sessionId,
                      QUrl(QStringLiteral("https://music.test/media/representations/song/high/content")),
                      actualProfile,
                      {});
    }
    void cancelBefore(quint64) override {}
};

class RepresentationHttpServer : public QTcpServer
{
public:
    int requests = 0;
    QByteArray lastRequest;
    bool preparing = false;
    bool unavailable = false;
    bool foreign = false;
    bool disconnectFirst = false;
    RepresentationHttpServer()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this]() {
            while (auto* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
                    QByteArray request = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", request);
                    const auto split = request.indexOf("\r\n\r\n");
                    if (split < 0) return;
                    const QByteArray header = request.left(split).toLower();
                    const auto lengthAt = header.indexOf("content-length: ");
                    const int length = lengthAt >= 0 ? header.mid(lengthAt + 16).split('\r').first().toInt() : 0;
                    if (request.size() < split + 4 + length || socket->property("answered").toBool()) return;
                    socket->setProperty("answered", true);
                    lastRequest = request;
                    ++requests;
                    if (disconnectFirst && requests == 1) { socket->abort(); return; }
                    const bool wait = preparing && requests == 1;
                    const int code = unavailable ? 503 : wait ? 202 : 200;
                    QJsonObject payload{{"state", unavailable ? "unavailable" : wait ? "preparing" : "ready"},
                        {"retry_after_seconds", 1}, {"message", unavailable ? "FFmpeg unavailable" : ""},
                        {"fallback", QJsonObject{{"stream_url", url().toString()}, {"actual_profile", "flac"}}}};
                    if (!wait && !unavailable) payload.insert("representation", QJsonObject{
                        {"content_url", foreign ? "https://foreign.test/media/representations/song/data-saver/content"
                                                : "/media/representations/song/data-saver/content"},
                        {"profile", "data-saver"}});
                    const QByteArray body = QJsonDocument(QJsonObject{{"payload", payload}}).toJson(QJsonDocument::Compact);
                    socket->write("HTTP/1.1 " + QByteArray::number(code) + " OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                        + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
    }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/media/stream/song").arg(serverPort())); }
};

class FakeLanConnections final : public QObject,
                                 public ILanConnectionService
{
    Q_OBJECT
    Q_INTERFACES(ILanConnectionService)
public:
    QList<LanServerCandidate> candidates() const override { return {}; }
    LanConnectionState state(const QString&) const override { return LanConnectionState::Online; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    LanRequestContext requestContext(const QString& serverId) const override
    {
        return {serverId, QByteArrayLiteral("token"), QByteArray(32, 'a')};
    }
    QByteArray observedFingerprint(const QString&) const override { return QByteArray(32, 'a'); }
    QString statusMessage(const QString&) const override { return {}; }
    void observe(QObject*, std::function<void()>) override {}
};

class LanRepresentationResolutionTest final : public QObject
{
    Q_OBJECT
private slots:
    void automaticFailureNeverProbesOriginal()
    {
        FakeProbe probe;
        FakeRepresentationClient representations;
        representations.reject = true;
        FakeLanConnections connections;
        DefaultMediaSourceResolver resolver(&probe, &representations);
        resolver.setLanConnectionService(&connections);
        QSignalSpy failed(&resolver, &IMediaSourceResolver::resolveFailed);
        PlaybackQueueItem item;
        item.musicId = "song";
        item.url = QUrl("https://music.test/media/stream/song");
        item.requestContextId = "server";
        item.requestedQualityProfile = "auto";
        resolver.resolve(1, item);
        QCOMPARE(failed.size(), 1);
        QVERIFY(probe.lastRequest.url.isEmpty());
        // An original-file download remains independent of automatic playback.
        item.requestedQualityProfile.clear();
        resolver.resolve(2, item);
        QCOMPARE(representations.calls, 1);
        QCOMPARE(probe.lastRequest.url, item.url);
    }

    void automaticPreparationPollsWithoutOriginalFallback()
    {
        RepresentationHttpServer server;
        server.preparing = true;
        LanRepresentationClient client;
        QSignalSpy selected(&client, &ILanRepresentationClient::selected);
        QSignalSpy failed(&client, &ILanRepresentationClient::failed);
        PlaybackQueueItem item;
        item.musicId = "song"; item.url = server.url(); item.requestedQualityProfile = "auto";
        item.networkHints.throughputKbps = 120;
        item.musicId = QStringLiteral("remote_asset_client_identity");
        const LanRequestContext context{"server", "token", QByteArray(32, 'a')};
        client.prepare(1, item, context);
        QTRY_COMPARE(server.requests, 1);
        QCOMPARE(selected.size(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(selected.size(), 1, 3500);
        QCOMPARE(failed.size(), 0);
        QCOMPARE(selected.first().at(2).toString(), QStringLiteral("data-saver"));
        QVERIFY(server.lastRequest.toLower().contains("authorization: bearer token"));
        QVERIFY(server.lastRequest.contains("\"throughput_kbps\":120"));
        QCOMPARE(server.requests, 2);
        QVERIFY(server.lastRequest.startsWith("POST /media/representations/song/auto/prepare "));
    }

    void cancellationStopsPendingPoll()
    {
        RepresentationHttpServer server;
        server.preparing = true;
        LanRepresentationClient client;
        QSignalSpy selected(&client, &ILanRepresentationClient::selected);
        QSignalSpy failed(&client, &ILanRepresentationClient::failed);
        PlaybackQueueItem item;
        item.musicId = "song"; item.url = server.url(); item.requestedQualityProfile = "auto";
        client.prepare(1, item, {});
        QTRY_COMPARE(server.requests, 1);
        client.cancelBefore(2);
        QTest::qWait(1200);
        QCOMPARE(server.requests, 1);
        QCOMPARE(selected.size(), 0);
        QCOMPARE(failed.size(), 0);
    }

    void preparationRetriesShortNetworkInterruption()
    {
        RepresentationHttpServer server;
        server.disconnectFirst = true;
        LanRepresentationClient client;
        QSignalSpy selected(&client, &ILanRepresentationClient::selected);
        QSignalSpy failed(&client, &ILanRepresentationClient::failed);
        PlaybackQueueItem item;
        item.musicId = "song"; item.url = server.url(); item.requestedQualityProfile = "auto";
        client.prepare(1, item, {});
        QTRY_COMPARE_WITH_TIMEOUT(selected.size(), 1, 4000);
        QCOMPARE(failed.size(), 0);
        QVERIFY(server.requests >= 2);
    }

    void rejectsUnavailableAndForeignRepresentations_data()
    {
        QTest::addColumn<bool>("foreign");
        QTest::newRow("unavailable") << false;
        QTest::newRow("foreign-origin") << true;
    }
    void rejectsUnavailableAndForeignRepresentations()
    {
        QFETCH(bool, foreign);
        RepresentationHttpServer server;
        server.unavailable = !foreign; server.foreign = foreign;
        LanRepresentationClient client;
        QSignalSpy selected(&client, &ILanRepresentationClient::selected);
        QSignalSpy failed(&client, &ILanRepresentationClient::failed);
        PlaybackQueueItem item;
        item.musicId = "song"; item.url = server.url(); item.requestedQualityProfile = "auto";
        client.prepare(1, item, {});
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(selected.size(), 0);
    }

    void requestedQualityBecomesActualCacheIdentity()
    {
        FakeProbe probe;
        FakeRepresentationClient representations;
        FakeLanConnections connections;
        DefaultMediaSourceResolver resolver(&probe, &representations);
        resolver.setLanConnectionService(&connections);
        QSignalSpy resolved(&resolver, &DefaultMediaSourceResolver::mediaResolved);

        PlaybackQueueItem item;
        item.musicId = QStringLiteral("song");
        item.url = QUrl(QStringLiteral("https://music.test/media/stream/song"));
        item.quality = QStringLiteral("flac");
        item.requestedQualityProfile = QStringLiteral("high");
        item.requestContextId = QStringLiteral("server");
        resolver.resolve(7, item);

        QCOMPARE(resolved.size(), 1);
        const PlayableMedia media = resolved.first().at(1).value<PlayableMedia>();
        QCOMPARE(media.qualityProfile, QStringLiteral("high"));
        QCOMPARE(media.playbackUrl, QUrl(QStringLiteral(
            "https://music.test/media/representations/song/high/content")));
        QCOMPARE(media.versionTag, QStringLiteral("etag:\"aac-v1\""));
    }
};

QTEST_MAIN(LanRepresentationResolutionTest)
#include "tst_lanrepresentationresolution.moc"
