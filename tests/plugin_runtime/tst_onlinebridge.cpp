#include "plugins/online_music/onlinemusicplugin.h"
#include "plugins/online_music/onlinemusicpage.h"
#include "interface/ILanLibraryService.h"
#include "interface/IAccountSessionService.h"
#include "interface/IUserDataSyncService.h"
#include "lan_test_host.h"
#include "plugins/online_music/accountpanel.h"
#include <QTableWidget>
#include <QStackedWidget>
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

class BridgeAccount final : public QObject, public IAccountSessionService
{
    Q_OBJECT
    Q_INTERFACES(IAccountSessionService)
public:
    AccountSessionSnapshot value;
    int loginCount = 0;
    int logoutCount = 0;
    AccountSessionSnapshot snapshot() const override { return value; }
    void login(const QString& serverId, const QString&, const QString&, bool) override
    { ++loginCount; value.serverId = serverId; value.state = AccountSessionState::SignedIn; notify(); }
    void logout() override
    { ++logoutCount; value = {}; notify(); }
    void observe(QObject* context, std::function<void()> observer) override
    { observers.append({context, std::move(observer)}); }
private:
    void notify() { for (const auto& item : observers) if (item.first) item.second(); }
    QList<QPair<QPointer<QObject>, std::function<void()>>> observers;
};

class BridgeSync final : public QObject, public IUserDataSyncService
{
    Q_OBJECT
    Q_INTERFACES(IUserDataSyncService)
public:
    UserDataSyncSnapshot value;
    int syncCount = 0;
    int keepCount = 0;
    int hideCount = 0;
    UserDataSyncSnapshot snapshot() const override { return value; }
    void synchronize() override { ++syncCount; }
    bool setFavorite(const HostMediaTrack&, bool, QString*) override { return true; }
    bool keepFavoriteOnDevice(const QString&, QString*) override
    { ++keepCount; return true; }
    bool hideFavoriteOnDevice(const QString&, QString*) override
    { ++hideCount; return true; }
    QList<SyncedInboxMessage> inbox() const override { return {}; }
    int unreadInboxCount() const override { return 0; }
    bool markInboxRead(const QString&, QString*) override { return true; }
    bool archiveInboxMessage(const QString&, QString*) override { return true; }
    void observe(QObject* context, std::function<void()> observer) override
    { observers.append({context, std::move(observer)}); }
private:
    QList<QPair<QPointer<QObject>, std::function<void()>>> observers;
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
        BridgeAccount account;
        BridgeSync sync;
        host.accountService = &account;
        host.syncService = &sync;
        OnlineMusicPlugin plugin;
        plugin.setCore(&host);
        QVERIFY2(plugin.initialize(), "Music hall must use the paired host capability, not legacy HTTP/login");
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<OnlineMusicPage*>(plugin.widget());
        QVERIFY(page);
        auto* accountPanel = page->findChild<AccountPanel*>();
        QVERIFY(accountPanel);
        account.login(QStringLiteral("server-A"), {}, {}, false);
        QCOMPARE(accountPanel->findChild<QStackedWidget*>()->currentIndex(), 1);
        auto* table = page->findChild<QTableWidget*>();
        QCOMPARE(table->rowCount(), 1);
        page->playRequested({track}, 0);
        QCOMPARE(host.plays, 1);
        page->downloadRequested(track);
        QCOMPARE(host.downloads, 1);
        QCOMPARE(host.lastTrack.requestContextId, QString("server-A"));
        QCOMPARE(host.lastTrack.streamUrl, track.streamUrl);
        page->favoriteRequested(track, false);
        QCOMPARE(host.favoriteChanges, 1);
        QVERIFY(sync.syncCount > 0);
        page->keepFavoriteOnDeviceRequested(track);
        page->hideFavoriteOnDeviceRequested(track);
        QCOMPARE(sync.keepCount, 1);
        QCOMPARE(sync.hideCount, 1);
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
