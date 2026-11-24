#include "pluginwidgethost.h"

#include "btform.h"
#include "interface/IPluginWidget.h"

#include <QLabel>
#include <QPointer>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTest>
#include <QVBoxLayout>

namespace
{
class FakePluginWidget final : public IPluginWidget
{
public:
    explicit FakePluginWidget(const QString& title)
        : m_title(title), m_page(new QWidget)
    {
        m_page->setObjectName(title);
    }

    ~FakePluginWidget() override
    {
        delete m_page.data();
    }

    QWidget* widget() const override { return m_page; }
    QString widgetTitle() const override { return m_title; }
    QIcon widgetIcon() const override { return {}; }

    QPointer<QWidget> page() const { return m_page; }

private:
    QString m_title;
    QPointer<QWidget> m_page;
};
}

class PluginWidgetHostTest final : public QObject
{
    Q_OBJECT

private slots:
    void commitAtomicallyReplacesGenerationAndPreservesNavigation();
    void rollbackRestoresCommittedGeneration();
    void failedFallbackOutlivesPluginPage();
    void nullPageGuardAllowsUnload();
    void embeddedGenerationsPreserveOtherPages();
    void authorizationHidesNavigationBlocksOpensAndSurvivesReload();
    void returningFromHostSettingsRestoresTheSelectedPlugin();
};

void PluginWidgetHostTest::returningFromHostSettingsRestoresTheSelectedPlugin()
{
    QStackedWidget stack;
    QWidget navigation;
    QVBoxLayout layout(&navigation);
    auto* settings = new QWidget;
    stack.addWidget(settings);
    PluginWidgetHost host(&stack);
    host.registerNavigationTarget(PluginNavigationPlacement::MyMusic, &navigation, &layout);
    FakePluginWidget first("first"), second("second");
    QVERIFY(host.mount("first", &first, PluginNavigationPlacement::MyMusic));
    QVERIFY(host.mount("second", &second, PluginNavigationPlacement::MyMusic));
    auto* firstButton = qobject_cast<BtForm*>(layout.itemAt(0)->widget());
    auto* secondButton = qobject_cast<BtForm*>(layout.itemAt(1)->widget());
    QVERIFY(firstButton && secondButton);
    host.show("first");
    QVERIFY(firstButton->isActive());
    QVERIFY(!secondButton->isActive());
    host.show("second");
    QVERIFY(!firstButton->isActive());
    QVERIFY(secondButton->isActive());
    stack.setCurrentWidget(settings);
    host.refreshNavigationSelection();
    QVERIFY(!firstButton->isActive() && !secondButton->isActive());
    stack.setCurrentWidget(second.widget()); // Host's history restores the actual page.
    host.refreshNavigationSelection();
    QVERIFY(secondButton->isActive());
    QVERIFY(!firstButton->isActive());
}

void PluginWidgetHostTest::authorizationHidesNavigationBlocksOpensAndSurvivesReload()
{
    QStackedWidget stack;
    QWidget navigation;
    QVBoxLayout layout(&navigation);
    auto* home = new QWidget;
    stack.addWidget(home);
    PluginWidgetHost host(&stack);
    host.registerNavigationTarget(PluginNavigationPlacement::MyMusic, &navigation, &layout);
    const QString id = QStringLiteral("qt_music.admin");
    host.setAccessAllowed(id, false);
    FakePluginWidget first(QStringLiteral("admin"));
    QVERIFY(host.commitGeneration(id, 1, &first, PluginNavigationPlacement::MyMusic));
    auto* button = navigation.findChild<BtForm*>();
    QVERIFY(button);
    QVERIFY(button->isHidden());
    QVERIFY(!host.show(id));
    QCOMPARE(stack.currentWidget(), home);

    host.setAccessAllowed(id, true);
    QVERIFY(!button->isHidden());
    QCOMPARE(host.show(id), first.widget());
    QSignalSpy closed(&host, &PluginWidgetHost::currentPluginPageRemoved);
    host.setAccessAllowed(id, false);
    QCOMPARE(closed.count(), 1);
    QCOMPARE(stack.currentWidget(), home);
    QVERIFY(button->isHidden());
    QVERIFY(!host.show(id));
    QVERIFY(host.prepareForQuiesce(id, 1));
    FakePluginWidget second(QStringLiteral("reloaded admin"));
    QVERIFY(host.commitGeneration(id, 2, &second, PluginNavigationPlacement::MyMusic));
    QVERIFY(button->isHidden());
    QVERIFY(!host.show(id));
    QCOMPARE(stack.currentWidget(), home);
    host.setAccessAllowed(id, true);
    QCOMPARE(host.show(id), second.widget());
    QVERIFY(host.unmount(id));
    host.setAccessAllowed(id, false);
    FakePluginWidget third(QStringLiteral("new admin"));
    QVERIFY(host.mount(id, &third, PluginNavigationPlacement::MyMusic));
    QVERIFY(!host.show(id));
    QVERIFY(navigation.findChild<BtForm*>()->isHidden());
}

void PluginWidgetHostTest::
    commitAtomicallyReplacesGenerationAndPreservesNavigation()
{
    QStackedWidget stack;
    QWidget navigation;
    QVBoxLayout navigationLayout(&navigation);
    PluginWidgetHost host(&stack);
    host.registerNavigationTarget(PluginNavigationPlacement::MyMusic,
                                  &navigation,
                                  &navigationLayout);

    FakePluginWidget v1(QStringLiteral("Version 1"));
    QVERIFY(host.commitGeneration(QStringLiteral("test.plugin"), 1,
                                  &v1,
                                  PluginNavigationPlacement::MyMusic));
    QWidget* v1Page = v1.widget();
    QCOMPARE(host.show(QStringLiteral("test.plugin")), v1Page);
    const auto buttons = navigation.findChildren<BtForm*>();
    QCOMPARE(buttons.size(), 1);
    BtForm* navigationButton = buttons.constFirst();

    QVERIFY(host.prepareForQuiesce(QStringLiteral("test.plugin"), 1));
    QVERIFY(stack.currentWidget() != v1Page);
    QVERIFY(!navigationButton->isEnabled());

    FakePluginWidget v2(QStringLiteral("Version 2"));
    QCOMPARE(stack.indexOf(v2.widget()), -1);
    QVERIFY(host.commitGeneration(QStringLiteral("test.plugin"), 2,
                                  &v2,
                                  PluginNavigationPlacement::MyMusic));

    QVERIFY(v1.page().isNull());
    QCOMPARE(stack.currentWidget(), v2.widget());
    QCOMPARE(navigation.findChildren<BtForm*>().size(), 1);
    QCOMPARE(navigation.findChildren<BtForm*>().constFirst(),
             navigationButton);
    QCOMPARE(navigationButton->accessibleName(),
             QStringLiteral("Version 2"));
    QVERIFY(navigationButton->isEnabled());
    QVERIFY(!host.hasLiveGenerationObjects(QStringLiteral("test.plugin"),
                                           1));
    QVERIFY(host.hasLiveGenerationObjects(QStringLiteral("test.plugin"),
                                          2));
}

void PluginWidgetHostTest::rollbackRestoresCommittedGeneration()
{
    QStackedWidget stack;
    QWidget navigation;
    QVBoxLayout navigationLayout(&navigation);
    PluginWidgetHost host(&stack);
    host.registerNavigationTarget(PluginNavigationPlacement::MyMusic,
                                  &navigation,
                                  &navigationLayout);
    FakePluginWidget v1(QStringLiteral("Version 1"));

    QVERIFY(host.commitGeneration(QStringLiteral("test.plugin"), 7,
                                  &v1,
                                  PluginNavigationPlacement::MyMusic));
    QCOMPARE(host.show(QStringLiteral("test.plugin")), v1.widget());
    QVERIFY(host.prepareForQuiesce(QStringLiteral("test.plugin"), 7));
    QVERIFY(host.restoreGeneration(QStringLiteral("test.plugin"), 7));

    QCOMPARE(stack.currentWidget(), v1.widget());
    QCOMPARE(host.show(QStringLiteral("test.plugin")), v1.widget());
    QVERIFY(navigation.findChild<BtForm*>()->isEnabled());
}

void PluginWidgetHostTest::failedFallbackOutlivesPluginPage()
{
    QStackedWidget stack;
    QWidget navigation;
    QVBoxLayout navigationLayout(&navigation);
    PluginWidgetHost host(&stack);
    host.registerNavigationTarget(PluginNavigationPlacement::MyMusic,
                                  &navigation,
                                  &navigationLayout);
    FakePluginWidget v1(QStringLiteral("Version 1"));

    QVERIFY(host.commitGeneration(QStringLiteral("test.plugin"), 3,
                                  &v1,
                                  PluginNavigationPlacement::MyMusic));
    host.show(QStringLiteral("test.plugin"));
    QVERIFY(host.prepareForQuiesce(QStringLiteral("test.plugin"), 3));
    host.showFailedFallback(QStringLiteral("test.plugin"),
                            QStringLiteral("rollback unavailable"));

    QVERIFY(v1.page().isNull());
    QVERIFY(!host.hasLiveGenerationObjects(QStringLiteral("test.plugin"),
                                           3));
    QWidget* fallback = host.show(QStringLiteral("test.plugin"));
    QVERIFY(fallback);
    QCOMPARE(stack.currentWidget(), fallback);
    QLabel* diagnostic = fallback->findChild<QLabel*>(
        QStringLiteral("pluginFailureDiagnostic"));
    QVERIFY(diagnostic);
    QCOMPARE(diagnostic->text(), QStringLiteral("rollback unavailable"));
}

void PluginWidgetHostTest::nullPageGuardAllowsUnload()
{
    QStackedWidget stack;
    QWidget navigation;
    QVBoxLayout navigationLayout(&navigation);
    PluginWidgetHost host(&stack);
    host.registerNavigationTarget(PluginNavigationPlacement::MyMusic,
                                  &navigation,
                                  &navigationLayout);
    FakePluginWidget plugin(QStringLiteral("Disposable"));

    QVERIFY(host.commitGeneration(QStringLiteral("test.plugin"), 9,
                                  &plugin,
                                  PluginNavigationPlacement::MyMusic));
    delete plugin.page().data();

    QVERIFY(!host.hasLiveGenerationObjects(QStringLiteral("test.plugin"),
                                           9));
    QVERIFY(host.unmount(QStringLiteral("test.plugin")));
}

void PluginWidgetHostTest::embeddedGenerationsPreserveOtherPages()
{
    QStackedWidget mainPages, embedded;
    auto* home = new QWidget;
    auto* record = new QWidget;
    mainPages.addWidget(home); embedded.addWidget(record);
    PluginWidgetHost host(&mainPages);
    const QString id = QStringLiteral("embedded");
    host.registerPageTarget(id, &embedded);
    QSignalSpy availability(&host, &PluginWidgetHost::pluginPageAvailabilityChanged);
    FakePluginWidget first(QStringLiteral("first"));
    QVERIFY(host.commitGeneration(id,1,&first,PluginNavigationPlacement::MyMusic));
    QCOMPARE(availability.count(),1);
    QCOMPARE(embedded.currentWidget(),record);
    QCOMPARE(mainPages.count(),1);
    host.show(id);
    QVERIFY(host.prepareForQuiesce(id,1));
    QVERIFY(host.restoreGeneration(id,1));
    QCOMPARE(embedded.currentWidget(),first.widget());
    QVERIFY(host.prepareForQuiesce(id,1));
    FakePluginWidget second(QStringLiteral("second"));
    QVERIFY(host.commitGeneration(id,2,&second,PluginNavigationPlacement::Hidden));
    QVERIFY(first.page().isNull());
    QCOMPARE(embedded.currentWidget(),second.widget());
    QCOMPARE(mainPages.currentWidget(),home);
    // Updating a background plugin must not reopen it over the record page.
    embedded.setCurrentWidget(record);
    QVERIFY(host.prepareForQuiesce(id,2));
    host.showFailedFallback(id,QStringLiteral("failed"));
    QCOMPARE(embedded.currentWidget(),record);
    QVERIFY(second.page().isNull());
    QVERIFY(host.show(id));
    QVERIFY(host.unmount(id));
    QCOMPARE(availability.count(),2);
    QCOMPARE(availability.last().at(1).toBool(),false);
    QCOMPARE(embedded.currentWidget(),record);
    QCOMPARE(embedded.count(),1);
    QCOMPARE(mainPages.currentWidget(),home);
}

QTEST_MAIN(PluginWidgetHostTest)
#include "tst_pluginwidgethost.moc"
