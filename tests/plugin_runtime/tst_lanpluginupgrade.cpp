#include "lan_test_host.h"
#include "pluginmanager.h"
#include "pluginwidgethost.h"
#include "plugincontrolpage.h"
#include "interface/IPluginWidget.h"
#include "lan_connection/lanlibraryruntime.h"
#include "lan_connection/lanconnectionservice.h"
#include <QFile>
#include <QFileInfo>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QSaveFile>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QVBoxLayout>

namespace {
const QString pluginId = QStringLiteral("qt_music.lan_library");

bool replaceLibrary(const QString& from, const QString& to)
{
    // Windows may briefly deny the atomic rename while the watcher or an
    // external reader inspects the DLL. Permanent copy failures still fail fast.
    QString lastError;
    for (int attempt = 0; attempt < 20; ++attempt) {
        QFile source(from);
        QSaveFile target(to);
        if (!source.open(QIODevice::ReadOnly) || !target.open(QIODevice::WriteOnly)) {
            qWarning() << "Cannot stage plugin replacement:" << source.errorString() << target.errorString();
            return false;
        }
        while (!source.atEnd()) {
            const auto bytes = source.read(256 * 1024);
            if (bytes.isEmpty() || target.write(bytes) != bytes.size()) {
                qWarning() << "Cannot copy plugin replacement:" << source.errorString() << target.errorString();
                return false;
            }
        }
        if (target.commit()) {
            if (attempt) qInfo() << "Atomic plugin replacement recovered after" << attempt << "retries:" << lastError;
            return true;
        }
        lastError = target.errorString();
        if (target.error() != QFileDevice::RenameError
            && target.error() != QFileDevice::PermissionsError) break;
        QTest::qWait(25);
    }
    qWarning() << "Cannot commit atomic plugin replacement:" << lastError;
    return false;
}

struct Fixture {
    explicit Fixture(ILanConnectionService* connections)
        : runtime(connections, nullptr), layout(&navigation), pages(&stack)
    {
        core.service = &runtime;
        manager.setCorePlugin(&core);
        manager.setWidgetHost(&pages);
        manager.setHotReloadEnabled(false);
        manager.setPluginDirectories({directory.path()});
        pages.registerNavigationTarget(PluginNavigationPlacement::OnlineMusic, &navigation, &layout);
        QObject::connect(&manager, &PluginManager::pluginStarted, &pages, [this](const QString& id) {
            pages.commitGeneration(id, manager.pluginInfo(id).activeGeneration,
                                   manager.pluginWidget(id), PluginNavigationPlacement::OnlineMusic);
        });
        QObject::connect(&manager, &PluginManager::pluginAboutToUnload, &pages,
                         [this](const QString& id) { pages.unmount(id); });
    }
    bool load()
    {
        if (!replaceLibrary(LAN_FIXTURE_V1, source())) return false;
        manager.autoLoad();
        return manager.pluginInfo(pluginId).state == PluginManager::PluginState::Started
            && pages.show(pluginId);
    }
    QString source() const { return directory.filePath("lan-plugin.dll"); }
    QTemporaryDir directory;
    LanLibraryRuntime runtime;
    LanTestHost core;
    QStackedWidget stack;
    QWidget navigation;
    QVBoxLayout layout;
    PluginWidgetHost pages;
    PluginManager manager;
};

class PageProbe final : public QObject {
public:
    int disables = 0;
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::EnabledChange && !static_cast<QWidget*>(object)->isEnabled())
            ++disables;
        return false;
    }
};

bool sendPlay(QWidget* page)
{
    const QList<HostMediaTrack> tracks;
    return QMetaObject::invokeMethod(page, "playRequested", Qt::DirectConnection,
                                    Q_ARG(QList<HostMediaTrack>, tracks), Q_ARG(int, 0));
}
}

class LanPluginUpgradeTest final : public QObject
{
    Q_OBJECT
private slots:
    void pluginManagementHidesAdministratorEntryUntilAuthorized()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(QFile::copy(QStringLiteral(ADMIN_PLUGIN_PATH),
                            directory.filePath(QFileInfo(QStringLiteral(ADMIN_PLUGIN_PATH)).fileName())));
        PluginManager manager;
        manager.setHotReloadEnabled(false);
        manager.setPluginDirectories({directory.path()});
        QString error;
        manager.loadPlugin(directory.filePath(QFileInfo(QStringLiteral(ADMIN_PLUGIN_PATH)).fileName()), &error);
        const QString adminId = QStringLiteral("qt_music.admin");
        QCOMPARE(manager.knownPlugins().size(), 1);
        PluginAdminModel model(&manager);
        QVERIFY(model.snapshot().rows.isEmpty());
        QVERIFY(!model.run(PluginAdminModel::Action::Enable, adminId).ok);
        model.setAdministrator(true);
        QCOMPARE(model.snapshot().rows.size(), 1);
        QCOMPARE(model.snapshot().rows.first().id, adminId);
        PluginControlPage page;
        page.setPluginManager(&manager);
        auto* table = page.findChild<QTableWidget*>(QStringLiteral("pluginTable"));
        QVERIFY(table);
        QCOMPARE(table->rowCount(), 0);
        page.setAdministrator(true);
        QCOMPARE(table->rowCount(), 1);
        table->selectRow(0);
        page.setAdministrator(false);
        QCOMPARE(table->rowCount(), 0);
        QVERIFY(page.findChild<QPlainTextEdit*>(QStringLiteral("pluginDiagnostics"))->toPlainText().isEmpty());
    }

    void watcherUpgrade_data()
    {
        QTest::addColumn<QString>("candidate");
        QTest::addColumn<bool>("success");
        QTest::addColumn<bool>("quiesced");
        QTest::newRow("commit") << QString(LAN_FIXTURE_V2) << true << true;
        QTest::newRow("start-rollback") << QString(LAN_FIXTURE_FAIL_START) << false << true;
        QTest::newRow("incompatible") << QString(LAN_FIXTURE_INCOMPATIBLE) << false << false;
        QTest::newRow("missing") << QString(LAN_FIXTURE_MISSING) << false << false;
    }

    void watcherUpgrade()
    {
        QFETCH(QString, candidate);
        QFETCH(bool, success);
        QFETCH(bool, quiesced);
        DisabledLanConnectionService connections;
        Fixture fixture(&connections);
        QVERIFY(fixture.load());
        const auto original = fixture.manager.pluginInfo(pluginId);
        QVERIFY(original.providedCapabilities.join('\n').contains("Started"));
        QVERIFY(original.resolvedCapabilities.join('\n').contains("qt_music.host@2.0.0"));
        PluginControlPage admin;
        admin.setPluginManager(&fixture.manager);
        auto* table = admin.findChild<QTableWidget*>("pluginTable");
        auto* details = admin.findChild<QPlainTextEdit*>("pluginDiagnostics");
        QVERIFY(table && details);
        table->selectRow(0);
        QVERIFY(details->toPlainText().contains("qt_music.host@2.0.0"));
        const auto screenshot = qEnvironmentVariable("QTMUSIC_TEST_SCREENSHOT_PATH");
        if (!screenshot.isEmpty()) {
            admin.resize(1100, 720);
            admin.show();
            QTest::qWait(50);
            QVERIFY(admin.grab().save(screenshot));
        }
        QSignalSpy diagnostics(&fixture.manager, &PluginManager::pluginDiagnosticsChanged);
        QPointer<QWidget> oldPage = fixture.stack.currentWidget();
        QPointer<QObject> oldObject = dynamic_cast<QObject*>(fixture.manager.pluginWidget(pluginId));
        auto* search = oldPage->findChild<QLineEdit*>("searchEdit");
        QVERIFY(search);
        search->setText("retain this search");
        PageProbe probe;
        oldPage->installEventFilter(&probe);
        QSignalSpy completed(&fixture.manager, &PluginManager::reloadFinished);
        fixture.manager.setHotReloadEnabled(true);
        QVERIFY(replaceLibrary(candidate, fixture.source()));
        QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, 8000);
        QVERIFY2(completed.at(0).at(1).toBool() == success,
                 qPrintable(completed.at(0).at(2).toString()));
        QCOMPARE(probe.disables > 0, quiesced);
        QVERIFY(fixture.runtime.acceptingRequests());
        QVERIFY(!fixture.manager.pluginInfo(pluginId).transactionPending);
        QVERIFY(!diagnostics.isEmpty());
        QTRY_VERIFY(!table->selectedItems().isEmpty());
        QCOMPARE(table->item(table->selectedItems().first()->row(), 0)->text(), pluginId);
        QCOMPARE(fixture.manager.pluginInfo(pluginId).state, PluginManager::PluginState::Started);
        QCOMPARE(fixture.manager.pluginIdForCapability("music.lan-source"), pluginId);
        if (success) {
            QVERIFY(oldPage.isNull());
            QVERIFY(oldObject.isNull());
            QVERIFY(fixture.manager.pluginInfo(pluginId).activeGeneration != original.activeGeneration);
            QCOMPARE(fixture.manager.pluginInfo(pluginId).version, QString("0.2.0"));
            QVERIFY(fixture.manager.pluginInfo(pluginId).failedSourceDigest.isEmpty());
        } else {
            QVERIFY(oldPage && oldObject);
            QCOMPARE(fixture.stack.currentWidget(), oldPage.data());
            QCOMPARE(search->text(), QString("retain this search"));
            QCOMPARE(fixture.manager.pluginInfo(pluginId).activeGeneration, original.activeGeneration);
            QCOMPARE(fixture.manager.pluginInfo(pluginId).sourceDigest, original.sourceDigest);
            QVERIFY(!fixture.manager.pluginInfo(pluginId).rollbackDiagnostic.isEmpty());
            QVERIFY(!fixture.manager.pluginInfo(pluginId).failedSourceDigest.isEmpty());
            QTRY_VERIFY(details->toPlainText().contains(QString::fromLatin1(
                fixture.manager.pluginInfo(pluginId).failedSourceDigest.toHex())));
        }
        QVERIFY(sendPlay(fixture.stack.currentWidget()));
        QCOMPARE(fixture.core.plays, 1);
        // Real filesystem replacements, not calls into private watcher slots.
        for (int i = 0; i < 3; ++i) {
            QVERIFY(replaceLibrary(candidate, fixture.source()));
            QTest::qWait(100);
        }
        QTest::qWait(1300);
        QCOMPARE(completed.count(), 1);
        QVERIFY(!fixture.manager.pluginInfo(pluginId).transactionPending);
        if (!success) {
            QVERIFY(replaceLibrary(LAN_FIXTURE_V2, fixture.source()));
            QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 2, 8000);
            QVERIFY2(completed.at(1).at(1).toBool(), qPrintable(completed.at(1).at(2).toString()));
            QVERIFY(oldPage.isNull());
            QVERIFY(oldObject.isNull());
        }
    }

    void pendingConnection_data()
    {
        QTest::addColumn<bool>("cancel");
        QTest::newRow("drain") << false;
        QTest::newRow("deadline-cancellation") << true;
    }

    void pendingConnection()
    {
        QFETCH(bool, cancel);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        auto credentials = std::make_unique<EphemeralLanCredentialStore>();
        LanServerCredential credential;
        credential.serverId = "pending";
        credential.baseUrl = QUrl(QString("https://127.0.0.1:%1").arg(server.serverPort()));
        credential.certificateSha256 = QByteArray(32, 'x');
        credential.deviceId = "test";
        credential.bearerToken = "token";
        QVERIFY(credentials->save(credential));
        LanConnectionService connections(std::move(credentials));
        Fixture fixture(&connections);
        QVERIFY(fixture.load());
        fixture.runtime.connectToServer("pending");
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 2000);
        std::unique_ptr<QTcpSocket> socket(server.nextPendingConnection());
        QCOMPARE(fixture.runtime.pendingOperationCount(), 1);
        QPointer<QWidget> oldPage = fixture.stack.currentWidget();
        QPointer<QObject> oldObject = dynamic_cast<QObject*>(fixture.manager.pluginWidget(pluginId));
        QSignalSpy completed(&fixture.manager, &PluginManager::reloadFinished);
        QVERIFY(replaceLibrary(LAN_FIXTURE_V2, fixture.source()));
        QString error;
        QVERIFY2(fixture.manager.requestReload(pluginId, &error), qPrintable(error));
        QTRY_VERIFY_WITH_TIMEOUT(!fixture.runtime.acceptingRequests(), 1000);
        QVERIFY(fixture.manager.pluginInfo(pluginId).providedCapabilities.join('\n').contains("unpublished"));
        QVERIFY(oldPage && oldObject);
        QCOMPARE(completed.count(), 0);
        QVERIFY(fixture.stack.currentWidget() != oldPage);
        QVERIFY(sendPlay(oldPage));
        QCOMPARE(fixture.core.plays, 0);
        if (!cancel) socket->abort();
        QTRY_COMPARE_WITH_TIMEOUT(completed.count(), 1, 6000);
        QVERIFY2(completed.at(0).at(1).toBool(), qPrintable(completed.at(0).at(2).toString()));
        QCOMPARE(fixture.runtime.pendingOperationCount(), 0);
        QVERIFY(fixture.runtime.acceptingRequests());
        QVERIFY(fixture.manager.pluginInfo(pluginId).providedCapabilities.join('\n').contains("Started"));
        QVERIFY(oldPage.isNull());
        QVERIFY(oldObject.isNull());
    }
};

QTEST_MAIN(LanPluginUpgradeTest)
#include "tst_lanpluginupgrade.moc"
