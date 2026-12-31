#include "widgets/pagetransitioncontroller.h"
#include "widgets/smoothscroll.h"
#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTest>
#include <QVBoxLayout>

class PageTransitionTest final : public QObject
{
    Q_OBJECT
    QWidget* addPage(QStackedWidget& stack, const QString& title)
    {
        auto* page = new QWidget;
        auto* layout = new QVBoxLayout(page);
        layout->addWidget(new QLabel(title));
        layout->addWidget(new QPushButton(title));
        stack.addWidget(page);
        return page;
    }
private slots:
    void init() { qApp->setProperty("qtMusicReducedMotion", false); }
    void cleanup() { qApp->setProperty("qtMusicReducedMotion", false); }

    void unloadingPluginReleasesApplicationFilter()
    {
        for (int i = 0; i < 32; ++i) {
            auto* page = new QWidget;
            QPointer<PageTransitionController> transition = PageTransitionController::watch(page);
            if (i % 2) {
                page->show();
                transition->reveal();
            }
            delete page;
            QVERIFY(transition.isNull());
            QCoreApplication::processEvents();
        }
    }

    void changesPageImmediatelyAndKeepsItsGeometry()
    {
        QStackedWidget stack; stack.resize(640, 420);
        addPage(stack,"First"); auto* second = addPage(stack,"Second");
        auto* transitions = PageTransitionController::install(&stack);
        QCOMPARE(PageTransitionController::install(&stack), transitions);
        stack.show(); QTest::qWait(10);
        stack.setCurrentWidget(second);
        QCOMPARE(stack.currentWidget(), second);
        QVERIFY(transitions->isRunning());
        const QRect destination = second->geometry();
        QTest::qWait(35);
        QCOMPARE(second->geometry(), destination);
        auto* overlay = stack.findChild<QWidget*>("pageTransitionOverlay");
        QVERIFY(overlay && overlay->isVisible());
        QVERIFY(overlay->testAttribute(Qt::WA_TransparentForMouseEvents));
        QCOMPARE(overlay->focusPolicy(), Qt::NoFocus);
        QTRY_VERIFY_WITH_TIMEOUT(!transitions->isRunning(), 1000);
        QVERIFY(!overlay->isVisible());
        QCOMPARE(second->geometry(), destination);
        QCOMPARE(second->graphicsEffect(), nullptr);
    }

    void crossfadeRetainsOutgoingPixelsAndRapidNavigationContinuesFromBlend()
    {
        QStackedWidget stack; stack.resize(360, 240);
        const auto coloredPage = [&stack](const QColor& color) {
            auto* page = new QWidget;
            QPalette palette; palette.setColor(QPalette::Window, color);
            page->setPalette(palette); page->setAutoFillBackground(true);
            stack.addWidget(page); return page;
        };
        coloredPage(QColor(200, 40, 40));
        auto* blue = coloredPage(QColor(40, 40, 200));
        auto* green = coloredPage(QColor(40, 180, 40));
        auto* motion = PageTransitionController::install(&stack);
        stack.show(); QTest::qWait(10);
        const auto pixel = [&stack] { return stack.grab().toImage().pixelColor(100, 100); };
        const QColor original = pixel();
        stack.setCurrentWidget(blue);
        // Even before the zero timer captures the destination, show the old
        // page at full opacity; an opaque blank veil fails this assertion.
        QCOMPARE(pixel(), original);
        QTest::qWait(110);
        const QColor blend = pixel();
        QVERIFY(blend.red() > 45 && blend.blue() > 45);
        stack.setCurrentWidget(green);
        const QColor interrupted = pixel();
        QVERIFY(qAbs(interrupted.red() - blend.red()) <= 2);
        QVERIFY(qAbs(interrupted.blue() - blend.blue()) <= 2);
        QTRY_VERIFY_WITH_TIMEOUT(!motion->isRunning(), 1000);
        QCOMPARE(pixel(), QColor(40, 180, 40));
    }

    void rapidNavigationAndUserInputStayResponsive()
    {
        QStackedWidget stack; stack.resize(640,420);
        auto* first = addPage(stack,"First"); auto* second = addPage(stack,"Second");
        auto* third = addPage(stack,"Third");
        auto* transitions = PageTransitionController::install(&stack);
        stack.show(); QTest::qWait(10);
        for (int i=0;i<12;++i) {
            stack.setCurrentWidget(second); stack.setCurrentWidget(first);
        }
        stack.setCurrentWidget(third);
        QTest::qWait(25);
        QCOMPARE(stack.currentWidget(),third);
        auto* button=third->findChild<QPushButton*>();
        QSignalSpy clicks(button,&QPushButton::clicked);
        QTest::mouseClick(button,Qt::LeftButton);
        QCOMPARE(clicks.count(),1);
        QVERIFY(!transitions->isRunning());
        QCOMPARE(stack.currentWidget(),third);
        QCOMPARE(stack.findChildren<QWidget*>("pageTransitionOverlay").size(),1);
    }

    void resizeThemeAndReducedMotionCancelPresentation()
    {
        QStackedWidget stack; stack.resize(640,420);
        auto* first=addPage(stack,"First"); auto* second=addPage(stack,"Second");
        auto* transitions=PageTransitionController::install(&stack);
        stack.show(); QTest::qWait(10);
        stack.setCurrentWidget(second); QVERIFY(transitions->isRunning());
        stack.resize(800,500); QVERIFY(!transitions->isRunning());
        stack.setCurrentWidget(first); QVERIFY(transitions->isRunning());
        qApp->setProperty("qtMusicTheme.revision", 999);
        QVERIFY(!transitions->isRunning());
        stack.setCurrentWidget(second); QVERIFY(transitions->isRunning());
        qApp->setProperty("qtMusicReducedMotion",true);
        QVERIFY(!transitions->isRunning());
        stack.setCurrentWidget(first); QVERIFY(!transitions->isRunning());
    }

    void nativeAndOptedOutPagesAreNeverCaptured()
    {
        QStackedWidget stack; stack.resize(640,420);
        addPage(stack,"First"); auto* native=addPage(stack,"Native video");
        native->findChild<QPushButton*>()->setAttribute(Qt::WA_NativeWindow);
        auto* disabled=addPage(stack,"Disabled"); disabled->setProperty("motionDisabled",true);
        auto* transitions=PageTransitionController::install(&stack);
        stack.show(); QTest::qWait(10);
        stack.setCurrentWidget(native); QVERIFY(!transitions->isRunning());
        stack.setCurrentWidget(disabled); QVERIFY(!transitions->isRunning());
        auto* overlay=stack.findChild<QWidget*>("pageTransitionOverlay");
        QVERIFY(overlay && !overlay->isVisible());
    }

    void sectionScrollAnimatesAndReducedMotionIsImmediate()
    {
        QScrollArea area; area.resize(400, 240); area.setWidgetResizable(true);
        auto* body = new QWidget;
        auto* rows = new QVBoxLayout(body);
        rows->addSpacing(800);
        auto* target = new QLabel("Final section"); rows->addWidget(target);
        rows->addSpacing(300);
        area.setWidget(body); area.show(); QTest::qWait(10);
        auto* bar = area.verticalScrollBar();
        SmoothScroll::to(&area, target);
        QCOMPARE(bar->value(), 0);
        QTest::qWait(90);
        QVERIFY(bar->value() > 0 && bar->value() < 780);
        // A scrollbar interaction takes over at the currently displayed offset.
        QTest::mouseClick(area.viewport(), Qt::LeftButton);
        const int interrupted = bar->value();
        QTest::qWait(240); QCOMPARE(bar->value(), interrupted);
        qApp->setProperty("qtMusicReducedMotion", true);
        SmoothScroll::to(&area, target);
        QCOMPARE(bar->value(), qMin(bar->maximum(), target->y() - 12));
    }

    void deletingPageAndHidingSurfaceReleaseOverlay()
    {
        QStackedWidget stack; stack.resize(640,420);
        addPage(stack,"First"); auto* second=addPage(stack,"Second");
        auto* transitions=PageTransitionController::install(&stack);
        stack.show(); QTest::qWait(10);
        stack.setCurrentWidget(second);
        delete second;
        stack.hide(); QCoreApplication::processEvents();
        QVERIFY(!transitions->isRunning());
        auto* overlay=stack.findChild<QWidget*>("pageTransitionOverlay");
        QVERIFY(overlay && !overlay->isVisible());
    }

    void manualEntranceAndNestedStackShareLifecycle()
    {
        QWidget page; page.resize(640,420); auto* layout=new QVBoxLayout(&page);
        auto* nested=new QStackedWidget; layout->addWidget(nested);
        addPage(*nested,"First"); auto* second=addPage(*nested,"Second");
        page.show(); QTest::qWait(10);
        auto* entrance=PageTransitionController::install(&page); entrance->reveal();
        QVERIFY(entrance->isRunning());
        auto* child=nested->findChild<PageTransitionController*>("pageTransitions",Qt::FindDirectChildrenOnly);
        QVERIFY(child);
        nested->setCurrentWidget(second);
        QVERIFY(child->isRunning()); QVERIFY(!entrance->isRunning());
        QTRY_VERIFY_WITH_TIMEOUT(!child->isRunning(),1000);
        entrance->reveal(); page.hide(); QVERIFY(!entrance->isRunning());
    }

    void sceneBackgroundUsesLightweightLiveVeil()
    {
        QWidget page; page.resize(640,420); page.show(); QTest::qWait(10);
        qApp->setProperty("qtMusicTheme.scene.image",QStringLiteral("scene.png"));
        auto* transitions=PageTransitionController::install(&page); transitions->reveal();
        QVERIFY(transitions->isRunning());
        auto* overlay=page.findChild<QWidget*>("pageTransitionOverlay"); QVERIFY(overlay);
        QVERIFY(overlay->property("veilOnly").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!transitions->isRunning(),1000);
        qApp->setProperty("qtMusicTheme.scene.image",QString{});
    }

    void standalonePluginShowsAnimateAndHideCleansUp()
    {
        QWidget page; page.resize(640,420);
        auto* transitions=PageTransitionController::watch(&page);
        page.show(); QCoreApplication::processEvents();
        QVERIFY(transitions->isRunning());
        page.hide(); QVERIFY(!transitions->isRunning());
        qApp->setProperty("qtMusicReducedMotion",true);
        page.show(); QCoreApplication::processEvents();
        QVERIFY(!transitions->isRunning());
    }

    void safeCatalogBoundaryAndLiveCanvasUseTheirOwnMotion()
    {
        QWidget videoPage; videoPage.setProperty("motionDisabled",true);
        auto* rows=new QVBoxLayout(&videoPage);
        auto* catalog=new QWidget; catalog->setProperty("motionBoundary",true);
        catalog->setProperty("motionLive",true); rows->addWidget(catalog);
        videoPage.resize(640,420); videoPage.show(); QTest::qWait(10);
        auto* motion=PageTransitionController::install(catalog); motion->reveal();
        QVERIFY(motion->isRunning());
        auto* overlay=catalog->findChild<QWidget*>("pageTransitionOverlay"); QVERIFY(overlay);
        QVERIFY(overlay->property("veilOnly").toBool());
        videoPage.hide(); QVERIFY(!motion->isRunning());
    }
};
QTEST_MAIN(PageTransitionTest)
#include "tst_pagetransition.moc"
