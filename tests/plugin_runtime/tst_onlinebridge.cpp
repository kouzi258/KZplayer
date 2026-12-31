#include "plugins/online_music/onlinemusicplugin.h"
#include "plugins/online_music/onlinemusicpage.h"
#include "interface/ILanLibraryService.h"
#include "interface/IAccountSessionService.h"
#include "interface/IUserDataSyncService.h"
#include "lan_test_host.h"
#include "plugins/online_music/accountpanel.h"
#include "plugineventbus.h"
#include "interface/PluginEvents.h"
#include <QTableView>
#include <QStackedWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QDialog>
#include <QTest>
#include <QScrollBar>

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
    int registrationCount = 0;
    bool registrationAvailable = true;
    AccountSessionSnapshot snapshot() const override { return value; }
    void login(const QString& serverId, const QString&, const QString&, bool) override
    { ++loginCount; value.serverId = serverId; value.state = AccountSessionState::SignedIn; notify(); }
    void logout() override
    { ++logoutCount; value = {}; notify(); }
    void observe(QObject* context, std::function<void()> observer) override
    { observers.append({context, std::move(observer)}); }
    bool canRegister(const QString& serverId) const override
    { return registrationAvailable && !serverId.isEmpty() && value.state != AccountSessionState::SignedIn; }
    void registerAccount(const QString& serverId, const QString& username,
                         const QString& displayName, const QString&, bool) override
    {
        ++registrationCount;
        value.serverId = serverId;
        value.userId = username;
        value.displayName = displayName;
        value.roles = {QStringLiteral("user")};
        value.state = AccountSessionState::SignedIn;
        notify();
    }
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
    void favoriteUpdatesKeepSongSelectionAndScroll()
    {
        OnlineMusicPage page; page.resize(900,600);
        QList<HostMediaTrack> tracks;
        for (int i=0;i<100;++i) {
            HostMediaTrack track; track.mediaId=QString::number(i); track.title=QString("Track %1").arg(i); tracks.append(track);
        }
        page.setTracks(tracks); page.show(); QCoreApplication::processEvents();
        auto* table=page.findChild<QTableView*>("onlineMusicTable"); QVERIFY(table);
        table->selectRow(50); table->scrollTo(table->model()->index(50,0));
        const int position=table->verticalScrollBar()->value(); QVERIFY(position>0);
        QSignalSpy resets(table->model(),&QAbstractItemModel::modelReset);
        page.setFavoriteIds({"50"});
        QCOMPARE(resets.size(),0);
        QCOMPARE(table->currentIndex().row(),50);
        QCOMPARE(table->verticalScrollBar()->value(),position);
        for (auto& track:tracks) track.mediaId="new-"+track.mediaId;
        page.setTracks(tracks);
        QCOMPARE(table->verticalScrollBar()->value(),0);
    }

    void mvActionsOnlyAppearForAvailableSongs()
    {
        OnlineMusicPage page;
        HostMediaTrack first; first.mediaId = QStringLiteral("with-mv"); first.title = QStringLiteral("Song");
        HostMediaTrack second; second.mediaId = QStringLiteral("without-mv"); second.title = QStringLiteral("Other");
        page.setTracks({first, second});
        page.resize(900,620); page.show();
        auto* table = page.findChild<QTableView*>("onlineMusicTable"); QVERIFY(table);
        QVERIFY(table->isColumnHidden(9));
        page.setMvAssets({first.mediaId});
        QCoreApplication::processEvents();
        QVERIFY(!table->isColumnHidden(9));
        QSignalSpy requested(&page, &OnlineMusicPage::mvRequested);
        auto click = [table](int row) {
            const auto index = table->model()->index(row,9);
            QTest::mouseClick(table->viewport(),Qt::LeftButton,{},table->visualRect(index).center());
        };
        click(1); QCOMPARE(requested.size(),0);
        click(0); QCOMPARE(requested.size(),1);
        QCOMPARE(requested.first().first().toString(), first.mediaId);
        page.setMvAssets({});
        QVERIFY(table->isColumnHidden(9));
    }

    void metadataUpdatesDoNotEndLoadingOrCreatePerTrackControls()
    {
        OnlineMusicPage page;
        QList<HostMediaTrack> songs;
        for (int i=0;i<30'000;++i) {
            HostMediaTrack song; song.mediaId=QString::number(i); song.title="Title "+song.mediaId;
            songs.append(song);
        }
        page.setTracks(songs);
        page.resize(850,520); page.show(); QCoreApplication::processEvents();
        auto* table = page.findChild<QTableView*>("onlineMusicTable"); QVERIFY(table);
        QCOMPARE(table->model()->rowCount(),songs.size());
        QVERIFY(table->viewport()->findChildren<QAbstractButton*>().size()<40);
        page.setLoading("Syncing");
        int changes = 0;
        connect(table->model(), &QAbstractItemModel::dataChanged, &page, [&] { ++changes; });
        QSet<QString> ids;
        for (const auto& song : songs) ids.insert(song.mediaId);
        page.setFavoriteIds(ids);
        page.setTrackIndicators({},ids,{});
        QCOMPARE(changes, 2);
        page.setFavoriteIds(ids);
        QCOMPARE(changes, 2);
        QCOMPARE(table->model()->index(29'999,4).data().toString(), QStringLiteral("已下载"));
        QVERIFY(!table->isEnabled());
        for (auto& song : songs) song.quality = QStringLiteral("FLAC");
        page.setTracks(songs);
        QCOMPARE(changes, 3);
        QCOMPARE(table->model()->index(0,3).data().toString(), QStringLiteral("FLAC"));
        QVERIFY(table->isEnabled());
        QSignalSpy play(&page,&OnlineMusicPage::playRequested);
        table->setCurrentIndex(table->model()->index(394,0));
        QTest::keyClick(table,Qt::Key_Return);
        QCOMPARE(play.size(),1);
        QCOMPARE(play.first().at(1).toInt(),394);
    }

    void registrationCanOpenFromServerBindingRequest()
    {
        BasicEventBus events;
        BridgeService service;
        service.value.activeServerId = QStringLiteral("server-a");
        LanTestHost host;
        host.events = &events;
        BridgeAccount account;
        BridgeSync sync;
        host.service = &service;
        host.accountService = &account;
        host.syncService = &sync;
        OnlineMusicPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        plugin.widget()->show();
        QVERIFY(events.publish(PluginEvents::AccountRegistrationRequested,
            {{QStringLiteral("serverId"), QStringLiteral("server-a")}}));
        auto* dialog = plugin.widget()->findChild<QDialog*>(QStringLiteral("accountRegistrationDialog"));
        QVERIFY(dialog && dialog->isVisible());
        dialog->reject();
        plugin.stopPlugin();
        QVERIFY(!events.publish(PluginEvents::AccountRegistrationRequested,
            {{QStringLiteral("serverId"), QStringLiteral("server-a")}}));
        QVERIFY(!dialog->isVisible());
    }

    void registrationAppearsAfterBindingValidatesAndSupportsRetry()
    {
        AccountPanel panel;
        panel.show();
        auto* entry = panel.findChild<QPushButton*>(QStringLiteral("accountRegisterButton"));
        QVERIFY(entry->isHidden());
        panel.setServerId(QStringLiteral("server-a"));
        QVERIFY(entry->isHidden());
        panel.setRegistrationAvailable(true);
        QVERIFY(!entry->isHidden());
        entry->click();
        auto* dialog = panel.findChild<QDialog*>(QStringLiteral("accountRegistrationDialog"));
        QVERIFY(dialog && dialog->isVisible());
        auto* username = dialog->findChild<QLineEdit*>(QStringLiteral("registrationUsername"));
        auto* password = dialog->findChild<QLineEdit*>(QStringLiteral("registrationPassword"));
        auto* confirm = dialog->findChild<QLineEdit*>(QStringLiteral("registrationConfirm"));
        auto* submit = dialog->findChild<QPushButton*>(QStringLiteral("registrationSubmitButton"));
        QSignalSpy registered(&panel, &AccountPanel::registrationRequested);
        username->setText(QStringLiteral(" alice "));
        password->setText(QStringLiteral("long-password"));
        confirm->setText(QStringLiteral("different-password"));
        QVERIFY(!submit->isEnabled());
        confirm->setText(QStringLiteral("long-password"));
        QVERIFY(submit->isEnabled());
        submit->click();
        QCOMPARE(registered.size(), 1);
        QCOMPARE(registered.first().at(0).toString(), QStringLiteral("server-a"));
        QCOMPARE(registered.first().at(1).toString(), QStringLiteral("alice"));
        QVERIFY(password->text().isEmpty() && confirm->text().isEmpty());
        QVERIFY(!submit->isEnabled());
        AccountSessionSnapshot failed;
        failed.state = AccountSessionState::Failed;
        failed.errorMessage = QStringLiteral("用户名已存在");
        panel.render(failed, {});
        QVERIFY(username->isEnabled());
        QCOMPARE(dialog->findChild<QLabel*>(QStringLiteral("registrationStatus"))->text(), failed.errorMessage);
        password->setText(QStringLiteral("long-password"));
        confirm->setText(QStringLiteral("long-password"));
        submit->click();
        QCOMPARE(registered.size(), 2);
        QSignalSpy cancelled(&panel, &AccountPanel::logoutRequested);
        panel.setServerId(QStringLiteral("server-b"));
        QCOMPARE(cancelled.size(), 1);
        QVERIFY(!dialog->isVisible());
    }

    void registrationRoutesThroughHostAndClosesOnSuccessfulLogin()
    {
        BridgeService service;
        service.value.activeServerId = QStringLiteral("server-a");
        LanTestHost host;
        BridgeAccount account;
        BridgeSync sync;
        host.service = &service;
        host.accountService = &account;
        host.syncService = &sync;
        OnlineMusicPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = plugin.widget();
        page->show();
        auto* panel = page->findChild<AccountPanel*>();
        auto* entry = panel->findChild<QPushButton*>(QStringLiteral("accountRegisterButton"));
        QVERIFY(entry->isVisible());
        entry->click();
        auto* dialog = panel->findChild<QDialog*>();
        dialog->findChild<QLineEdit*>(QStringLiteral("registrationUsername"))->setText(QStringLiteral("new-user"));
        dialog->findChild<QLineEdit*>(QStringLiteral("registrationPassword"))->setText(QStringLiteral("long-password"));
        dialog->findChild<QLineEdit*>(QStringLiteral("registrationConfirm"))->setText(QStringLiteral("long-password"));
        dialog->findChild<QPushButton*>(QStringLiteral("registrationSubmitButton"))->click();
        QCOMPARE(account.registrationCount, 1);
        QCOMPARE(account.value.userId, QStringLiteral("new-user"));
        QVERIFY(!dialog->isVisible());
        QVERIFY(entry->isHidden());
    }

    void accountPanelValidatesAndSubmitsCredentials()
    {
        AccountPanel panel;
        auto* username = panel.findChild<QLineEdit*>(QStringLiteral("accountUsername"));
        auto* password = panel.findChild<QLineEdit*>(QStringLiteral("accountPassword"));
        auto* login = panel.findChild<QPushButton*>(QStringLiteral("accountLoginButton"));
        QSignalSpy requests(&panel, &AccountPanel::loginRequested);
        QVERIFY(!login->isEnabled());
        username->setText(QStringLiteral(" alice "));
        password->setText(QStringLiteral("secret"));
        QVERIFY(!login->isEnabled());
        panel.setServerId(QStringLiteral("server-A"));
        QVERIFY(password->text().isEmpty());
        password->setText(QStringLiteral("secret"));
        QVERIFY(login->isEnabled());
        QTest::keyClick(password, Qt::Key_Return);
        QCOMPARE(requests.size(), 1);
        QCOMPARE(requests.first().at(0).toString(), QStringLiteral("server-A"));
        QCOMPARE(requests.first().at(1).toString(), QStringLiteral("alice"));
        QCOMPARE(requests.first().at(2).toString(), QStringLiteral("secret"));
        QVERIFY(password->text().isEmpty());
        AccountSessionSnapshot account;
        account.state = AccountSessionState::Authenticating;
        panel.render(account, {});
        password->setText(QStringLiteral("another"));
        panel.setServerId(QStringLiteral("server-A"));
        QVERIFY(!login->isEnabled());
        QVERIFY(!username->isEnabled());
        QSignalSpy cancelled(&panel, &AccountPanel::logoutRequested);
        panel.findChild<QPushButton*>(QStringLiteral("accountCancelButton"))->click();
        QCOMPARE(cancelled.size(), 1);
    }

    void accountPanelShowsCurrentIdentityAndSyncErrors()
    {
        AccountPanel panel;
        panel.setServerId(QStringLiteral("server-B"));
        AccountSessionSnapshot account;
        account.userId = QStringLiteral("alice");
        account.displayName = QStringLiteral("<b>Alice</b>");
        account.serverId = QStringLiteral("server-A");
        account.roles = {QStringLiteral("admin")};
        account.state = AccountSessionState::SignedIn;
        UserDataSyncSnapshot sync;
        sync.accountId = QStringLiteral("alice");
        sync.errorMessage = QStringLiteral("offline");
        sync.unreadInboxCount = 3;
        panel.render(account, sync);
        auto* identity = panel.findChild<QLabel*>(QStringLiteral("accountIdentityLabel"));
        QCOMPARE(identity->textFormat(), Qt::PlainText);
        QVERIFY(identity->text().contains(QStringLiteral("server-A")));
        QVERIFY(identity->text().contains(QStringLiteral("<b>Alice</b>")));
        auto* retry = panel.findChild<QPushButton*>(QStringLiteral("accountSyncButton"));
        QVERIFY(retry->isEnabled());
        QCOMPARE(panel.findChild<QLabel*>(QStringLiteral("accountErrorLabel"))->text(), QStringLiteral("offline"));
        QVERIFY(panel.findChild<QPushButton*>(QStringLiteral("accountInboxButton"))->text().contains(QStringLiteral("3")));
        account.state = AccountSessionState::Refreshing;
        panel.render(account, sync);
        QVERIFY(!retry->isEnabled());
        account.state = AccountSessionState::Failed;
        account.errorMessage = QStringLiteral("connection lost");
        panel.render(account, sync);
        QVERIFY(retry->isEnabled());
        QCOMPARE(panel.findChild<QStackedWidget*>()->currentIndex(), 1);
        QCOMPARE(panel.findChild<QLabel*>(QStringLiteral("accountErrorLabel"))->text(), QStringLiteral("connection lost"));
        account = {};
        panel.render(account, sync);
        QVERIFY(panel.findChild<QLabel*>(QStringLiteral("accountErrorLabel"))->isHidden());
        QCOMPARE(panel.findChild<QStackedWidget*>()->currentIndex(), 0);
    }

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
        auto* table = page->findChild<QTableView*>();
        QCOMPARE(table->model()->rowCount(), 1);
        page->resize(900,600); page->show(); QCoreApplication::processEvents();
        table->setCurrentIndex(table->model()->index(0,0));
        QTest::keyClick(table,Qt::Key_Return);
        QCOMPARE(host.plays, 1);
        const auto download = table->model()->index(0,8);
        QTest::mouseClick(table->viewport(),Qt::LeftButton,{},table->visualRect(download).center());
        QCOMPARE(host.downloads, 1);
        QCOMPARE(host.lastTrack.requestContextId, QString("server-A"));
        QCOMPARE(host.lastTrack.streamUrl, track.streamUrl);
        const auto favorite = table->model()->index(0,6);
        QTest::mouseClick(table->viewport(),Qt::LeftButton,{},table->visualRect(favorite).center());
        QCOMPARE(host.favoriteChanges, 1);
        QVERIFY(sync.syncCount > 0);
        page->keepFavoriteOnDeviceRequested(track);
        page->hideFavoriteOnDeviceRequested(track);
        QCOMPARE(sync.keepCount, 1);
        QCOMPARE(sync.hideCount, 1);
        plugin.onSearchRequested({}, {{"keyword", "absent"}});
        QCOMPARE(table->model()->rowCount(), 0);
        emit service.changed(service.value);
        QCOMPARE(table->model()->rowCount(), 0);
        auto* search=page->findChild<QLineEdit*>("musicHallSearch");
        QVERIFY(search);
        QCOMPARE(search->text(), QString("absent"));
        search->selectAll();
        QTest::keyClick(search,Qt::Key_Backspace);
        QCOMPARE(table->model()->rowCount(), 1);
        service.value.activeServerId.clear();
        emit service.changed(service.value);
        QCOMPARE(table->model()->rowCount(), 0);
        QVERIFY(plugin.stopPlugin());
        page->downloadRequested(track);
        QCOMPARE(host.downloads, 1);
        emit service.changed(service.value);
        QCOMPARE(table->model()->rowCount(), 0);
        plugin.cleanup();
        QVERIFY(!plugin.widget());
    }
};
QTEST_MAIN(OnlineBridgeTest)
#include "tst_onlinebridge.moc"
