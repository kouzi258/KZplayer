#include "lan_connection/lanmvclient.h"
#include "lan_connection/lancatalogclient.h"
#include "lan_connection/lanconnectionservice.h"
#include "lan_connection/lancredentialstore.h"
#include "library_core/librarycore.h"
#include "library_core/mvlibrarybridge.h"
#include "tests/lan_connection/lan_server_process.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>

static bool writeFile(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath()); QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
class LanMvClientTest : public QObject {
    Q_OBJECT
private slots:
    void rejectsCrossOriginAndIncompleteMetadata() {
        const QUrl base("https://music.test:9001");
        QJsonObject video{{"mv_id", "mv"}, {"music_id", "song"}, {"title", "Song"},
            {"stream_url", "https://music.test:9001/media/mv/mv?v=v1"}, {"etag", "\"v1\""},
            {"version_tag", "v1"}, {"file_size", 10}, {"content_type", "video/mp4"}, {"accepts_ranges", true}};
        const auto decode = [&]() {
            const auto body = QJsonDocument(QJsonObject{{"code", 0}, {"payload", QJsonObject{
                {"revision", "one"}, {"total", 1}, {"list", QJsonArray{video}}}}}).toJson();
            QString revision, error; int total; QList<ServerMvVideo> result;
            return LanMvClient::decodePage(body, base, "server", &revision, &total, &result, &error);
        };
        QVERIFY(decode());
        video["stream_url"] = "https://foreign.test/media/mv/mv"; QVERIFY(!decode());
        video["stream_url"] = "http://music.test:9001/media/mv/mv"; QVERIFY(!decode());
        video["stream_url"] = "https://music.test:9001/media/mv/mv";
        video["file_size"] = -1; QVERIFY(!decode());
        video["file_size"] = 10; video["etag"] = "W/\"v1\""; QVERIFY(!decode());
    }
    void localFirstAndAuthenticatedServerFallback() {
        const auto node = qEnvironmentVariable("QTMUSIC_TEST_NODE");
        const auto serverRoot = qEnvironmentVariable("QTMUSIC_TEST_LAN_SERVER_ROOT");
        QVERIFY2(!node.isEmpty() && !serverRoot.isEmpty(), "Configure the real Node server for MV integration");
        QTemporaryDir directory; QVERIFY(directory.isValid());
        const QString data = directory.filePath("server");
        QVERIFY(writeFile(QDir(data).filePath("music/Singer - Song.mp3"), "audio-fixture"));
        QVERIFY(writeFile(QDir(data).filePath("music/No Video.mp3"), "audio-two"));
        const QByteArray videoBytes("0123456789abcdefghijklmnopqrstuvwxyz");
        QVERIFY(writeFile(QDir(data).filePath("music/MV_Video/Singer - Song.mp4"), videoBytes));
        LanServerProcess server(node, serverRoot); QString error;
        QVERIFY2(server.start(data, &error), qPrintable(error));
        LanConnectionService connections(std::make_unique<EphemeralLanCredentialStore>(), 1);
        connections.addManualAddress(server.serverUrl().toString());
        QVERIFY(!connections.candidates().isEmpty());
        const QString initial = connections.candidates().first().serverId;
        connections.connectToServer(initial);
        QString serverId;
        QTRY_VERIFY_WITH_TIMEOUT(([&] {
            for (const auto& candidate : connections.candidates())
                if (connections.state(candidate.serverId) == LanConnectionState::PairingRequired) { serverId = candidate.serverId; return true; }
            return false;
        })(), 10000);
        QString code; QVERIFY2(server.issuePairingCode(&code, &error), qPrintable(error));
        connections.pair(serverId, code, true);
        QTRY_COMPARE_WITH_TIMEOUT(connections.state(serverId), LanConnectionState::Online, 10000);
        LanCatalogClient catalog(&connections);
        QSignalSpy snapshots(&catalog, &LanCatalogClient::snapshotReady);
        catalog.fetchSnapshot(serverId);
        QTRY_COMPARE_WITH_TIMEOUT(snapshots.size(), 1, 10000);
        LibraryCore library; LibraryOpenOptions options; options.databasePath = directory.filePath("library.db");
        QVERIFY(library.open(options).isReady());
        const auto snapshot = qvariant_cast<RemoteCatalogSnapshot>(snapshots.first().first());
        QVERIFY2(library.applyRemoteSnapshot(snapshot, &error), qPrintable(error));
        const QString appDirectory = directory.filePath("client");
        const QString local = QDir(appDirectory).filePath("MV_Video/Singer - Song.mp4");
        QVERIFY(writeFile(local, "local-copy"));
        MvLibraryBridge bridge(&library, appDirectory);
        bridge.setLanConnectionService(&connections);
        QTRY_VERIFY_WITH_TIMEOUT(!bridge.videos().isEmpty(), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(([&] {
            const auto videos = bridge.videos();
            return std::any_of(videos.cbegin(), videos.cend(), [&](const auto& video) { return bridge.serverVideo(video.mvId) && video.localAvailable; });
        })(), 10000);
        auto bound = bridge.videos().first();
        QVERIFY(bound.audioAssetId.startsWith("remote_asset_"));
        QCOMPARE(bridge.videos().size(), 1);
        QVERIFY(!server.redactedLogs().contains("/media/mv/"));
        QObject owner; QUrl resolved; QString resolutionError;
        bridge.resolveVideo(bound.mvId, &owner, [&](const QUrl& url, const QString& reason) { resolved = url; resolutionError = reason; });
        QCOMPARE(resolved, QUrl::fromLocalFile(local));
        QVERIFY(resolutionError.isEmpty());
        QVERIFY(!server.redactedLogs().contains("/media/mv/"));
        QVERIFY(QFile::remove(local)); bridge.refreshRemoteBindings();
        resolved.clear();
        bridge.resolveVideo(bound.mvId, &owner, [&](const QUrl& url, const QString& reason) { resolved = url; resolutionError = reason; });
        QTRY_VERIFY_WITH_TIMEOUT(!resolved.isEmpty() || !resolutionError.isEmpty(), 10000);
        QVERIFY2(resolutionError.isEmpty(), qPrintable(resolutionError));
        QCOMPARE(resolved.host(), QStringLiteral("127.0.0.1"));
        QCOMPARE(resolved.scheme(), QStringLiteral("http"));
        QVERIFY(!resolved.toString().contains(QString::fromUtf8(connections.requestContext(serverId).bearerToken)));
        QNetworkAccessManager network;
        QNetworkRequest request(resolved); request.setRawHeader("Range", "bytes=3-6");
        auto* reply = network.get(request); QSignalSpy finished(reply, &QNetworkReply::finished);
        QTRY_VERIFY_WITH_TIMEOUT(reply->isFinished(), 10000);
        QCOMPARE(reply->error(), QNetworkReply::NoError);
        QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 206);
        QCOMPARE(reply->readAll(), QByteArray("3456")); reply->deleteLater();
        QTRY_VERIFY_WITH_TIMEOUT(server.redactedLogs().contains("/media/mv/"), 3000);
        bool called = false; auto* cancelledOwner = new QObject;
        bridge.resolveVideo(bound.mvId, cancelledOwner, [&](const QUrl&, const QString&) { called = true; });
        delete cancelledOwner; QTest::qWait(100); QVERIFY(!called);
        const auto requests = server.redactedLogs().count("/media/mv/");
        bridge.resolveVideo("absent", &owner, [&](const QUrl& url, const QString& reason) { QVERIFY(url.isEmpty()); QVERIFY(!reason.isEmpty()); });
        QTest::qWait(100); QCOMPARE(server.redactedLogs().count("/media/mv/"), requests);
        connections.forget(serverId);
        QTRY_VERIFY_WITH_TIMEOUT(([&] { for (const auto& video : bridge.videos()) if (!video.preferredUrl().isEmpty()) return false; return true; })(), 3000);
    }
};
QTEST_GUILESS_MAIN(LanMvClientTest)
#include "tst_lanmvclient.moc"
