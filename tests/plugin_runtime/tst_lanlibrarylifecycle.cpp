#include "lan_connection/lanlibraryruntime.h"
#include "lan_connection/lanconnectionservice.h"
#include "plugins/lan_library/lanlibraryplugin.h"
#include "plugins/lan_library/lanlibrarypage.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include <QPointer>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QTcpServer>
#include <QTest>
#include "lan_test_host.h"

class LanLibraryLifecycleTest final : public QObject
{
    Q_OBJECT
private slots:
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

        auto* serverPanel = page->findChild<QFrame*>(
            QStringLiteral("serverPanel"));
        QVERIFY(serverPanel);
        QVERIFY(serverPanel->minimumWidth() >= 260);
        QVERIFY(serverPanel->maximumWidth() <= 300);

        auto* search = page->findChild<QLineEdit*>(
            QStringLiteral("searchEdit"));
        QVERIFY(search);
        QCOMPARE(search->sizePolicy().horizontalPolicy(),
                 QSizePolicy::Expanding);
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
