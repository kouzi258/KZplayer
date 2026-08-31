#include "pluginwidgethost.h"

#include "btform.h"
#include "interface/IPluginWidget.h"

#include <QLabel>
#include <QPointer>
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
};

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

QTEST_MAIN(PluginWidgetHostTest)
#include "tst_pluginwidgethost.moc"
