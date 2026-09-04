#include "plugins/online_music/onlinemusicplugin.h"
#include "plugins/online_music/onlinemusicpage.h"
#include "interface/ILanLibraryService.h"
#include "lan_test_host.h"
#include <QTableWidget>
#include <QTest>

class BridgeService final : public QObject, public ILanLibraryService
{
    Q_OBJECT
    Q_INTERFACES(ILanLibraryService)
public:
    LanLibrarySnapshot value;
    LanLibrarySnapshot lanLibrarySnapshot() const override { return value; }
    bool acceptingRequests() const override { return true; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void setActiveServer(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    void synchronize(const QString&) override {}
    void setPreferredQualityProfile(const QString&) override {}
    QMetaObject::Connection observeLanLibrary(QObject* context,
        std::function<void(const LanLibrarySnapshot&)> observer) override
    { return connect(this, &BridgeService::changed, context, std::move(observer)); }
signals:
    void changed(const LanLibrarySnapshot& snapshot);
};

class OnlineBridgeTest final : public QObject
{
    Q_OBJECT
private slots:
    void pairedHostWorksWithoutLegacyLogin()
    {
        BridgeService service;
        service.value.enabled = true;
        service.value.activeServerId = "server-A";
        LanLibraryServer server;
        server.serverId = "server-A";
        server.state = LanLibraryServerState::Online;
        service.value.servers.append(server);
        HostMediaTrack track;
        track.mediaId = "track";
        track.title = "Remote song";
        track.streamUrl = QUrl("https://server.test/media/stream/track");
        track.downloadUrl = QUrl("https://server.test/media/download/track");
        track.requestContextId = "server-A";
        service.value.tracks.append({track, true, false});
        HostMediaTrack other = track;
        other.requestContextId = "server-B";
        service.value.tracks.append({other, true, false});
        LanTestHost host;
        host.service = &service;
        OnlineMusicPlugin plugin;
        plugin.setCore(&host);
        QVERIFY2(plugin.initialize(), "Music hall must use the paired host capability, not legacy HTTP/login");
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<OnlineMusicPage*>(plugin.widget());
        QVERIFY(page);
        auto* table = page->findChild<QTableWidget*>();
        QCOMPARE(table->rowCount(), 1);
        page->playRequested({track}, 0);
        QCOMPARE(host.plays, 1);
        page->downloadRequested(track);
        QCOMPARE(host.downloads, 1);
        QCOMPARE(host.lastTrack.requestContextId, QString("server-A"));
        QCOMPARE(host.lastTrack.streamUrl, track.streamUrl);
        plugin.onSearchRequested({}, {{"keyword", "absent"}});
        QCOMPARE(table->rowCount(), 0);
        QVERIFY(plugin.stopPlugin());
        page->downloadRequested(track);
        QCOMPARE(host.downloads, 1);
        emit service.changed(service.value);
        QCOMPARE(table->rowCount(), 0);
        plugin.cleanup();
        QVERIFY(!plugin.widget());
    }
};
QTEST_MAIN(OnlineBridgeTest)
#include "tst_onlinebridge.moc"
