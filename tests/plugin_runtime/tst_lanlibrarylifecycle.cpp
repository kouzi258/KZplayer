#include "lan_connection/lanlibraryruntime.h"
#include "lan_connection/lanconnectionservice.h"
#include "plugins/lan_library/lanlibraryplugin.h"
#include "plugins/lan_library/lanlibrarypage.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include <QPointer>
#include <QTcpServer>
#include <QTest>

class Host final : public IBasePlugin, public IHostCapabilityProvider,
                   public IHostMediaActions
{
public:
    QObject* service = nullptr;
    int plays = 0;
    QObject* hostCapability(const QString& id) const override
    { return id == PluginCapabilities::LanLibrary ? service : nullptr; }
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return nullptr; }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IConfigManager* configManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return nullptr; }
    IHostMediaActions* hostMediaActions() const override { return const_cast<Host*>(this); }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
    bool playQueue(const QList<HostMediaTrack>&, int, QString*) override { ++plays; return true; }
    bool download(const HostMediaTrack&, QString*) override { return true; }
    bool setFavoriteProjection(const HostMediaTrack&, bool, QString*) override { return true; }
};

class LanLibraryLifecycleTest final : public QObject
{
    Q_OBJECT
private slots:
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
        Host host;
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
