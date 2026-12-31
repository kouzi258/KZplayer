#include "lan_connection/lanlibraryruntime.h"
#include "lan_connection/lanconnectionservice.h"
#include "plugins/lan_library/lanlibraryplugin.h"
#include "plugins/lan_library/lanlibrarypage.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/IAccountSessionService.h"
#include <QPointer>
#include <QFrame>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTableView>
#include <QCheckBox>
#include <QListWidget>
#include <QTest>
#include "lan_test_host.h"
#include "plugineventbus.h"
#include "interface/PluginEvents.h"

class RegistrationEvents final : public QObject
{
    Q_OBJECT
public:
    QList<QPair<QString, QVariantMap>> received;
public slots:
    void record(const QString& type, const QVariantMap& data) { received.append({type, data}); }
};

class RegistrationLibrary final : public QObject, public ILanLibraryService
{
    Q_OBJECT
    Q_INTERFACES(ILanLibraryService)
public:
    LanLibrarySnapshot value;
    LanLibrarySnapshot lanLibrarySnapshot() const override { return value; }
    bool acceptingRequests() const override { return true; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    QString selection;
    void setActiveServer(const QString& id) override { selection = id; }
    void connectToServer(const QString&) override {}
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    void synchronize(const QString&) override {}
    void setPreferredQualityProfile(const QString&) override {}
    QMetaObject::Connection observeLanLibrary(QObject* context,
        std::function<void(const LanLibrarySnapshot&)> observer) override
    { return connect(this, &RegistrationLibrary::changed, context, std::move(observer)); }
signals:
    void changed(const LanLibrarySnapshot& value);
};

class RegistrationAccount final : public QObject, public IAccountSessionService
{
    Q_OBJECT
    Q_INTERFACES(IAccountSessionService)
public:
    AccountSessionSnapshot value;
    AccountSessionSnapshot snapshot() const override { return value; }
    void login(const QString&, const QString&, const QString&, bool) override {}
    void logout() override {}
    bool canRegister(const QString& serverId) const override
    { return serverId == QStringLiteral("paired-server") && value.userId.isEmpty(); }
    void observe(QObject* context, std::function<void()> observer) override
    { connect(this, &RegistrationAccount::changed, context, std::move(observer)); }
signals:
    void changed();
};

class LanLibraryLifecycleTest final : public QObject
{
    Q_OBJECT
private slots:
    void mvActionsOnlyAppearForAvailableSongs()
    {
        RegistrationLibrary library;
        library.value.enabled = true; library.value.activeServerId = QStringLiteral("server");
        LanLibraryServer server; server.serverId = QStringLiteral("server"); server.state = LanLibraryServerState::Online;
        library.value.servers.append(server);
        LanLibraryTrack track; track.media.requestContextId = server.serverId; track.media.mediaId = QStringLiteral("with-mv");
        track.media.title = QStringLiteral("Song"); track.available = true;
        library.value.tracks.append(track);
        LanLibraryPage page(&library);
        page.resize(850,560); page.show();
        auto* table = page.findChild<QTableView*>("trackTable"); QVERIFY(table);
        QVERIFY(table->isColumnHidden(7));
        page.setMvAssets({track.media.mediaId});
        QCoreApplication::processEvents();
        QVERIFY(!table->isColumnHidden(7));
        QSignalSpy requested(&page, &LanLibraryPage::mvRequested);
        const auto mv = table->model()->index(0,7);
        QTest::mouseClick(table->viewport(),Qt::LeftButton,{},table->visualRect(mv).center());
        QCOMPARE(requested.size(),1);
        QCOMPARE(requested.first().first().toString(), track.media.mediaId);
        page.setMvAssets({});
        QVERIFY(table->isColumnHidden(7));
    }

    void addressAndSyncReflectWhatTheServerCanDo()
    {
        RegistrationLibrary library;
        library.value.enabled = true;
        LanLibraryServer server;
        server.serverId = library.value.activeServerId = "studio";
        server.addresses = {"https://host:9001"};
        server.state = LanLibraryServerState::Discovered;
        library.value.servers.append(server);
        LanLibraryPage page(&library);
        auto* input = page.findChild<QLineEdit*>("manualAddressEdit");
        auto* add = page.findChild<QPushButton*>("addAddressButton");
        auto* sync = page.findChild<QPushButton*>("syncButton");
        QVERIFY(input && add && sync);
        input->setText("https://host/music");
        add->click();
        QCOMPARE(input->text(), "https://host/music");
        QVERIFY(!sync->isEnabled());
        input->setText("host:9001");
        add->click();
        QVERIFY(input->text().isEmpty());
        QCOMPARE(library.selection, QString("studio"));
        library.value.servers.first().state = LanLibraryServerState::Online;
        emit library.changed(library.value);
        QVERIFY(sync->isEnabled());
        library.value.syncing = true;
        emit library.changed(library.value);
        QVERIFY(!sync->isEnabled());
    }

    void pairingApprovalBelongsToOneServerAndCertificate()
    {
        RegistrationLibrary library;
        library.value.enabled = true;
        for (const auto& id : {QString("A"),QString("B")}) {
            LanLibraryServer server;
            server.serverId=id; server.displayName=id; server.fingerprint=QString(64,id[0]);
            server.state=LanLibraryServerState::PairingRequired;
            library.value.servers.append(server);
        }
        library.value.activeServerId="A";
        LanLibraryPage page(&library);
        auto* list=page.findChild<QListWidget*>("serverList");
        auto* check=page.findChild<QCheckBox*>("fingerprintCheck");
        auto* code=page.findChild<QLineEdit*>("pairingCodeEdit");
        auto* submit=page.findChild<QPushButton*>("pairButton");
        QVERIFY(list && check && code && submit);
        code->setText("123456"); check->setChecked(true);
        QVERIFY(submit->isEnabled());
        emit library.changed(library.value);
        QVERIFY(check->isChecked() && !code->text().isEmpty());
        list->setCurrentRow(1);
        QCOMPARE(page.activeServerId(),QString("B"));
        QVERIFY(!check->isChecked() && code->text().isEmpty() && !submit->isEnabled());
        code->setText("654321"); check->setChecked(true);
        library.value.servers[1].fingerprint=QString(64,'c');
        emit library.changed(library.value);
        QVERIFY(!check->isChecked() && code->text().isEmpty() && !submit->isEnabled());
    }

    void pairedServerOffersRegistrationEntry()
    {
        BasicEventBus events;
        RegistrationEvents received;
        events.subscribe(PluginEvents::PluginWidgetOpenRequested,
            IBaseEventBus::Subscription(&received, SLOT(record(QString,QVariantMap))));
        events.subscribe(PluginEvents::AccountRegistrationRequested,
            IBaseEventBus::Subscription(&received, SLOT(record(QString,QVariantMap))));
        RegistrationLibrary service;
        service.value.enabled = true;
        service.value.activeServerId = QStringLiteral("paired-server");
        LanLibraryServer server;
        server.serverId = service.value.activeServerId;
        server.displayName = QStringLiteral("Home server");
        server.state = LanLibraryServerState::PairingRequired;
        service.value.servers.append(server);
        RegistrationAccount account;
        LanTestHost host;
        host.events = &events;
        host.service = &service;
        host.accountService = &account;
        LanLibraryPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = plugin.widget();
        page->show();
        auto* registration = page->findChild<QPushButton*>(QStringLiteral("lanRegisterButton"));
        QVERIFY2(registration, "The server binding page must provide a registration entry");
        QVERIFY(!registration->isVisible());
        service.value.servers[0].state = LanLibraryServerState::Online;
        emit service.changed(service.value);
        QVERIFY(registration->isVisible());
        QSignalSpy requests(page, SIGNAL(accountRegistrationRequested(QString)));
        registration->click();
        QCOMPARE(requests.size(), 1);
        QCOMPARE(requests.first().first().toString(), service.value.activeServerId);
        QCOMPARE(received.received.size(), 2);
        QCOMPARE(received.received[0].first, PluginEvents::PluginWidgetOpenRequested);
        QCOMPARE(received.received[0].second.value(QStringLiteral("pluginId")).toString(),
            QStringLiteral("qt_music.online_music"));
        QCOMPARE(received.received[1].first, PluginEvents::AccountRegistrationRequested);
        QCOMPARE(received.received[1].second.value(QStringLiteral("serverId")).toString(),
            service.value.activeServerId);
        account.value.userId = QStringLiteral("signed-in-user");
        account.value.state = AccountSessionState::SignedIn;
        emit account.changed();
        QVERIFY(!registration->isVisible());
        account.value = {};
        emit account.changed();
        QVERIFY(registration->isVisible());
        plugin.cleanup();
    }

    void layoutContract()
    {
        DisabledLanConnectionService connections;
        LanLibraryRuntime runtime(&connections, nullptr);
        LanTestHost host;
        host.service = &runtime;
        LanLibraryPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());

        QWidget* page = plugin.widget();
        QVERIFY(page);
        QVERIFY(page->findChild<QWidget*>(QStringLiteral("lanPageHeader")));
        QVERIFY(page->findChild<QWidget*>(QStringLiteral("lanConnectionBar")));
        QVERIFY(page->findChild<QWidget*>(QStringLiteral("lanStatusPanel")));
        QVERIFY(page->findChild<QWidget*>(QStringLiteral("lanToolBar")));
        QVERIFY(page->findChild<QLabel*>(QStringLiteral("lanEmptyState")));
        auto* quality = page->findChild<QComboBox*>(QStringLiteral("qualityCombo"));
        QVERIFY(quality);
        QCOMPARE(quality->currentData().toString(), QStringLiteral("auto"));
        QVERIFY(quality->findData(QStringLiteral("original")) >= 0);
        runtime.setPreferredQualityProfile(QStringLiteral("original"));
        QCOMPARE(quality->currentData().toString(), QStringLiteral("original"));
        runtime.setPreferredQualityProfile(QStringLiteral("auto"));
        QCOMPARE(quality->currentData().toString(), QStringLiteral("auto"));

        auto* serverPanel = page->findChild<QFrame*>(
            QStringLiteral("serverPanel"));
        QVERIFY(serverPanel);
        page->resize(720,480); page->show(); QCoreApplication::processEvents();
        QVERIFY(serverPanel->width() >= 180);
        QVERIFY(serverPanel->width() <= 190);
        QCOMPARE(page->width(),720);
        page->resize(1200,760); QCoreApplication::processEvents();
        QVERIFY(serverPanel->width() >= 180);
        QVERIFY(serverPanel->width() <= 240);

        auto* search = page->findChild<QLineEdit*>(
            QStringLiteral("searchEdit"));
        QVERIFY(search);
        QCOMPARE(search->sizePolicy().horizontalPolicy(),
                 QSizePolicy::Expanding);
        QVERIFY(search->width() >= 180);
        plugin.cleanup();
    }

    void runtimeGateAndCancellation()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        auto store = std::make_unique<EphemeralLanCredentialStore>();
        LanServerCredential credential;
        credential.serverId = "test";
        credential.baseUrl = QUrl(QString("https://127.0.0.1:%1").arg(server.serverPort()));
        credential.certificateSha256 = QByteArray(32, 'x');
        credential.deviceId = "device";
        credential.bearerToken = "token";
        QVERIFY(store->save(credential));
        LanConnectionService connections(std::move(store));
        LanLibraryRuntime runtime(&connections, nullptr);
        QObject oldOwner, newOwner;
        QVERIFY(runtime.acceptingRequests());
        runtime.connectToServer("test");
        QCOMPARE(runtime.pendingOperationCount(), 1);
        QVERIFY(runtime.suspendRequests(&oldOwner));
        runtime.connectToServer("test");
        QCOMPARE(runtime.pendingOperationCount(), 1);
        runtime.setActiveServer("blocked");
        QCOMPARE(runtime.lanLibrarySnapshot().activeServerId, QString("test"));
        runtime.resumeRequests(&newOwner);
        QVERIFY(!runtime.acceptingRequests());
        runtime.cancelPendingOperations();
        QTRY_COMPARE(runtime.pendingOperationCount(), 0);
        QCOMPARE(connections.state("test"), LanConnectionState::Offline);
        runtime.resumeRequests(&oldOwner);
        QVERIFY(runtime.acceptingRequests());
        runtime.setActiveServer("resumed");
        QCOMPARE(runtime.lanLibrarySnapshot().activeServerId, QString("resumed"));
        auto* transient = new QObject;
        QVERIFY(runtime.suspendRequests(transient));
        QVERIFY(runtime.suspendRequests(&oldOwner));
        delete transient;
        QVERIFY(!runtime.acceptingRequests());
        runtime.resumeRequests(&oldOwner);
        QVERIFY(runtime.acceptingRequests());
    }

    void pluginQuiesceResumeAndHandoff()
    {
        DisabledLanConnectionService connections;
        LanLibraryRuntime runtime(&connections, nullptr);
        LanTestHost host;
        host.service = &runtime;
        LanLibraryPlugin oldPlugin, candidate;
        oldPlugin.setCore(&host);
        candidate.setCore(&host);
        QVERIFY(oldPlugin.initialize());
        QVERIFY(oldPlugin.startPlugin());
        QVERIFY(oldPlugin.canHotReload());
        auto* page = qobject_cast<LanLibraryPage*>(oldPlugin.widget());
        QPointer<QWidget> guard(page);
        QVERIFY(page);
        page->playRequested({}, 0);
        QCOMPARE(host.plays, 1);
        QVERIFY(candidate.initialize());
        QVERIFY(oldPlugin.beginQuiesce(QDeadlineTimer(1000)));
        QVERIFY(!page->isEnabled());
        page->playRequested({}, 0);
        QCOMPARE(host.plays, 1);
        QCOMPARE(oldPlugin.pendingOperationCount(), 0);
        QVERIFY(oldPlugin.resumeAfterRollback());
        QVERIFY(page->isEnabled());
        page->playRequested({}, 0);
        QCOMPARE(host.plays, 2);
        QVERIFY(oldPlugin.beginQuiesce(QDeadlineTimer(1000)));
        QVERIFY(candidate.startPlugin());
        QVERIFY(oldPlugin.stopPlugin());
        oldPlugin.cleanup();
        QVERIFY(guard.isNull());
        QVERIFY(runtime.acceptingRequests());
        QVERIFY(candidate.widget()->isEnabled());
        qobject_cast<LanLibraryPage*>(candidate.widget())->playRequested({}, 0);
        QCOMPARE(host.plays, 3);
        candidate.cleanup();
        QCOMPARE(candidate.pendingOperationCount(), 0);
    }
};

QTEST_MAIN(LanLibraryLifecycleTest)
#include "tst_lanlibrarylifecycle.moc"
