#include "pluginmanager.h"
#include "pluginwidgethost.h"
#include "interface/IPluginWidget.h"
#include <QFile>
#include <QPluginLoader>
#include <QPointer>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QVBoxLayout>

class PluginManagerTransactionTest final : public QObject
{
    Q_OBJECT
private slots:
    void upgrade_data();
    void upgrade();
    void busyColdUnloadRetainsGeneration();
};

void PluginManagerTransactionTest::upgrade_data()
{
    QTest::addColumn<QString>("candidate");
    QTest::addColumn<bool>("succeeds");
    QTest::newRow("commit") << QString(FIXTURE_V2) << true;
    QTest::newRow("initialize-rollback") << QString(FIXTURE_FAIL_INIT_PATH) << false;
    QTest::newRow("start-rollback") << QString(FIXTURE_FAIL_START_PATH) << false;
    QTest::newRow("invalid-candidate") << QString() << false;
}

void PluginManagerTransactionTest::upgrade()
{
    QFETCH(QString, candidate);
    QFETCH(bool, succeeds);
    QTemporaryDir directory;
    const QString source = directory.filePath("plugin.dll");
    QVERIFY(QFile::copy(FIXTURE_V1, source));
    QStackedWidget stack;
    QWidget navigation;
    QVBoxLayout layout(&navigation);
    PluginWidgetHost host(&stack);
    host.registerNavigationTarget(PluginNavigationPlacement::MyMusic, &navigation, &layout);
    PluginManager manager;
    manager.setHotReloadEnabled(false);
    manager.setWidgetHost(&host);
    const QString id("test.transaction");
    QString error;
    QVERIFY2(manager.loadPlugin(source, &error), qPrintable(error));
    const auto original = manager.pluginInfo(id);
    QVERIFY(host.commitGeneration(id, original.activeGeneration,
                                  manager.pluginWidget(id), PluginNavigationPlacement::MyMusic));
    QPointer<QWidget> oldPage(host.show(id));
    QPointer<QObject> oldInstance(dynamic_cast<QObject*>(manager.pluginWidget(id)));
    QVERIFY(oldInstance);
    QCOMPARE(manager.pluginCapability("test.output", ">=1.0.0 <2.0.0"), oldInstance.data());
    QVERIFY(oldPage);
    QVERIFY(QFile::remove(source));
    if (candidate.isEmpty()) {
        QFile invalid(source);
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        QCOMPARE(invalid.write("invalid DLL"), qint64(11));
    } else {
        QVERIFY(QFile::copy(candidate, source));
    }
    if (succeeds) {
        oldPage->setProperty("pending", 1);
        QTimer::singleShot(150, &manager, [oldPage, oldInstance] {
            QVERIFY(oldPage);
            QVERIFY(oldInstance);
            oldPage->setProperty("pending", 0);
        });
    }
    QSignalSpy finished(&manager, &PluginManager::reloadFinished);
    QVERIFY2(manager.requestReload(id, &error), qPrintable(error));
    QCOMPARE(manager.pluginInfo(id).activeGeneration, original.activeGeneration);
    QVERIFY(manager.pluginInfo(id).transactionPending);
    QVERIFY(!manager.pluginCapability("test.output", ">=1.0.0 <2.0.0"));
    QVERIFY(manager.requestReload(id, &error)); // Duplicate request is coalesced.
    QVERIFY(!manager.stopPlugin(id, &error));
    QVERIFY(!manager.unloadPlugin(id, &error, true));
    QVERIFY(!manager.disablePlugin(id, &error));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QCOMPARE(finished.at(0).at(1).toBool(), succeeds);
    QVERIFY(!manager.pluginInfo(id).transactionPending);
    QCOMPARE(manager.pluginInfo(id).state, PluginManager::PluginState::Started);
    QCOMPARE(manager.pluginCapability("test.output", ">=1.0.0 <2.0.0"),
             dynamic_cast<QObject*>(manager.pluginWidget(id)));
    if (succeeds)
    {
        QVERIFY(oldPage.isNull());
        QVERIFY(oldInstance.isNull());
        QVERIFY(manager.pluginInfo(id).activeGeneration != original.activeGeneration);
        QCOMPARE(manager.pluginInfo(id).version, QString("2.0.0"));
        QCOMPARE(stack.currentWidget(), manager.pluginWidget(id)->widget());
        auto* loader = manager.findChild<QPluginLoader*>();
        QVERIFY(loader && loader->isLoaded());
        QVERIFY(!loader->loadHints().testFlag(QLibrary::PreventUnloadHint));
    }
    else
    {
        QVERIFY(oldPage);
        QVERIFY(oldInstance);
        QCOMPARE(manager.pluginInfo(id).activeGeneration, original.activeGeneration);
        QCOMPARE(stack.currentWidget(), oldPage.data());
        QCOMPARE(manager.pluginInfo(id).sourceDigest, original.sourceDigest);
        QVERIFY(!manager.pluginInfo(id).rollbackDiagnostic.isEmpty());
    }
    // Watcher notifications for an already committed or rejected digest are no-ops.
    manager.setHotReloadEnabled(true);
    for (int i = 0; i < 3; ++i)
        QVERIFY(QMetaObject::invokeMethod(&manager, "onPluginFileChanged", Qt::DirectConnection,
                                          Q_ARG(QString, source)));
    QTest::qWait(650);
    QCOMPARE(finished.count(), 1);
    QVERIFY(!manager.pluginInfo(id).transactionPending);
    manager.setHotReloadEnabled(false);
    // Explicit retry is allowed even when the source digest is unchanged.
    QVERIFY(manager.requestReload(id, &error));
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 5000);
    QCOMPARE(finished.at(1).at(1).toBool(), succeeds);
}

void PluginManagerTransactionTest::busyColdUnloadRetainsGeneration()
{
    QTemporaryDir directory;
    const QString source = directory.filePath("plugin.dll");
    QVERIFY(QFile::copy(FIXTURE_V1, source));
    PluginManager manager;
    manager.setHotReloadEnabled(false);
    QString error;
    const QString id("test.transaction");
    QVERIFY2(manager.loadPlugin(source, &error), qPrintable(error));
    auto* loader = manager.findChild<QPluginLoader*>();
    QVERIFY(loader && loader->isLoaded());
    const auto cached = loader->fileName();
    QVERIFY(cached != source && QFile::exists(cached));
    QPointer<QObject> instance(dynamic_cast<QObject*>(manager.pluginWidget(id)));
    QPointer<QWidget> page(manager.pluginWidget(id)->widget());
    QVERIFY(page && instance);
    page->setProperty("pending", 1);
    QVERIFY(!manager.unloadPlugin(id, &error, true));
    QVERIFY(!error.isEmpty());
    QVERIFY(page && instance);
    QCOMPARE(manager.pluginInfo(id).state, PluginManager::PluginState::Failed);
    QVERIFY(QFile::exists(cached));
    page->setProperty("pending", 0);
    QVERIFY2(manager.unloadPlugin(id, &error, true), qPrintable(error));
    QVERIFY(page.isNull());
    QVERIFY(instance.isNull());
    QVERIFY(!QFile::exists(cached));
    QVERIFY(QFile::exists(source));
    QCOMPARE(manager.pluginInfo(id).activeGeneration, quint64(0));
}

QTEST_MAIN(PluginManagerTransactionTest)
#include "tst_pluginmanagertransaction.moc"
