#include "btform.h"
#include "themediconbutton.h"
#include "themeruntime.h"
#include "widgets/navigationindicator.h"

#include <QApplication>
#include <QDir>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QFontDatabase>
#include <QPropertyAnimation>
#include <QSignalSpy>
#include <QTest>
#include <QVBoxLayout>

namespace {
void hover(QWidget& widget)
{
    QEnterEvent enter({30, 19}, {30, 19}, {30, 19});
    QApplication::sendEvent(&widget, &enter);
}

bool atRest(const QWidget& widget)
{
    for (const auto* animation : widget.findChildren<QAbstractAnimation*>())
        if (animation->state() != QAbstractAnimation::Stopped) return false;
    return true;
}

void finishAnimations(QWidget& widget)
{
    for (auto* animation : widget.findChildren<QAbstractAnimation*>())
        if (animation->state() == QAbstractAnimation::Running)
            animation->setCurrentTime(animation->duration());
}
}

class HomeMotionTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
#ifdef Q_OS_WIN
        // The offscreen platform does not automatically load the system's CJK fonts.
        const auto fontPath = QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/msyh.ttc");
        const int id = QFontDatabase::addApplicationFont(fontPath);
        if (id >= 0) QApplication::setFont(QFont(QFontDatabase::applicationFontFamilies(id).first(), 10));
#endif
    }

    void init()
    {
        qApp->setProperty("qtMusicReducedMotion", false);
        ThemeRuntime::instance().apply(*qApp, QtMusicTheme::themeById("studio_light"));
    }

    void hoverKeepsPlayingUntilThePointerLeaves()
    {
        BtForm entry;
        entry.resize(190, 38);
        entry.setIconAndText(":/images/assistant.png", QStringLiteral("音乐助手"), 1001);
        entry.show();
        QCoreApplication::processEvents();
        const auto initial = entry.geometry();
        QSignalSpy activated(&entry, &BtForm::btClick);
        hover(entry);
        auto* gesture = entry.findChild<QVariantAnimation*>("homeGesture");
        QVERIFY(gesture && gesture->state() == QAbstractAnimation::Running);
        for (auto* fade : entry.findChildren<QPropertyAnimation*>())
            if (fade->state() == QAbstractAnimation::Running) fade->setCurrentTime(fade->duration());
        QCOMPARE(entry.hoverProgress(), 1.0);
        gesture->setCurrentTime(180);
        const auto icon = entry.grab(QRect(10, 3, 32, 32)).toImage();
        const auto record = entry.grab(QRect(133, 3, 50, 32)).toImage();
        gesture->setCurrentTime(365);
        QVERIFY(entry.grab(QRect(10, 3, 32, 32)).toImage() != icon);
        QVERIFY(entry.grab(QRect(133, 3, 50, 32)).toImage() != record);
        QCOMPARE(entry.geometry(), initial);
        QCOMPARE(gesture->loopCount(), -1);
        const int cycle = gesture->duration();
        gesture->setCurrentTime(5 * cycle + 180);
        QCOMPARE(gesture->state(), QAbstractAnimation::Running);
        const auto bars = entry.grab(QRect(134, 5, 20, 28)).toImage();
        const auto vinyl = entry.grab(QRect(155, 4, 24, 30)).toImage();
        gesture->setCurrentTime(5 * cycle + 410);
        QVERIFY(entry.grab(QRect(134, 5, 20, 28)).toImage() != bars);
        QVERIFY(entry.grab(QRect(155, 4, 24, 30)).toImage() != vinyl);
        // Only the initial entrance may fade the record. It must stay present
        // when either the gesture or the turntable wraps around.
        for (const int time : {cycle - 1, cycle, cycle + 1, 2 * cycle + 60, 5 * cycle}) {
            gesture->setCurrentTime(time);
            const auto disc = entry.grab(QRect(155, 4, 24, 30)).toImage();
            const auto ratio = disc.devicePixelRatio();
            QVERIFY(disc.pixelColor(qRound(5 * ratio), qRound(15 * ratio)).lightness() < 160);
        }
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(&entry, &leave);
        QTRY_COMPARE(entry.hoverProgress(), 0.0);
        QVERIFY(atRest(entry));
        QCOMPARE(activated.count(), 0);
    }

    void passingAcrossRowsDoesNotTriggerTheFlourish()
    {
        BtForm entry;
        entry.resize(190, 38);
        entry.setIconAndText(":/images/phone.png", QStringLiteral("手机联动"), 2);
        entry.show();
        QCoreApplication::processEvents();
        hover(entry);
        auto* gesture = entry.findChild<QVariantAnimation*>("homeGesture");
        QVERIFY(gesture);
        gesture->setCurrentTime(42);
        const auto right = entry.grab(QRect(136, 3, 45, 32)).toImage();
        gesture->setCurrentTime(53);
        QCOMPARE(entry.grab(QRect(136, 3, 45, 32)).toImage(), right);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(&entry, &leave);
        QCOMPARE(gesture->state(), QAbstractAnimation::Stopped);
        finishAnimations(entry);
        QVERIFY(atRest(entry));
        const auto before = entry.grab().toImage();
        hover(entry);
        gesture->setCurrentTime(215);
        QVERIFY(gesture->currentValue().toReal() > 0.0);
        QApplication::sendEvent(&entry, &leave);
        finishAnimations(entry);
        QCOMPARE(entry.grab().toImage(), before);
        QVERIFY(atRest(entry));
    }

    void immediateReentryKeepsTheCurrentPose()
    {
        BtForm entry;
        entry.resize(190, 38);
        entry.setIconAndText(":/images/speed.png", QStringLiteral("音乐倍速"), 4);
        entry.show();
        QCoreApplication::processEvents();
        hover(entry);
        auto* gesture = entry.findChild<QVariantAnimation*>("homeGesture");
        QVERIFY(gesture);
        gesture->setCurrentTime(280);
        entry.setHoverProgress(0.8);
        const auto frame = entry.grab().toImage();
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(&entry, &leave);
        hover(entry);
        QCOMPARE(gesture->currentTime(), 280);
        QCOMPARE(entry.grab().toImage(), frame);
        ThemedIconButton header;
        header.enableHomeMotion();
        header.show();
        hover(header);
        QTest::mousePress(&header, Qt::LeftButton);
        header.hide();
        QVERIFY(atRest(header));
        QCOMPARE(header.hoverProgress(), 0.0);
        QCOMPARE(header.pressProgress(), 0.0);
        QTest::mouseRelease(&header, Qt::LeftButton);
    }

    void iconGesturesReturnToTheirOriginalPixels_data()
    {
        QTest::addColumn<QString>("stem");
        QTest::addColumn<bool>("header");
        for (auto* stem : {"playlist", "assistant", "phone", "speaker", "speed", "upload",
                           "servers", "music", "like", "local", "recent"})
            QTest::newRow(stem) << QString::fromLatin1(stem) << false;
        for (auto* stem : {"Email", "skin", "settings", "download"})
            QTest::newRow(stem) << QString::fromLatin1(stem) << true;
    }

    void iconGesturesReturnToTheirOriginalPixels()
    {
        QFETCH(QString, stem);
        QFETCH(bool, header);
        ThemedIconButton tool;
        tool.resize(36, 36);
        tool.setIconStem(stem);
        tool.enableHomeMotion();
        BtForm row;
        row.resize(190, 38);
        row.setIconAndText(QString(":/images/%1.png").arg(stem), QStringLiteral("示例"), 1);
        QWidget* widget = header ? static_cast<QWidget*>(&tool) : static_cast<QWidget*>(&row);
        const QRect icon = header ? widget->rect() : QRect(10, 3, 32, 32);
        widget->show();
        QCoreApplication::processEvents();
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(widget, &leave);
        finishAnimations(*widget);
        const auto before = widget->grab(icon).toImage();
        hover(*widget);
        for (auto* fade : widget->findChildren<QPropertyAnimation*>())
            if (fade->state() == QAbstractAnimation::Running) fade->setCurrentTime(fade->duration());
        auto* gesture = widget->findChild<QVariantAnimation*>("homeGesture");
        QVERIFY(gesture);
        gesture->setCurrentTime(220);
        const auto middle = widget->grab(icon).toImage();
        gesture->setCurrentTime(460);
        QVERIFY(widget->grab(icon).toImage() != middle);
        QApplication::sendEvent(widget, &leave);
        finishAnimations(*widget);
        QCOMPARE(widget->grab(icon).toImage(), before);
        QVERIFY(atRest(*widget));
    }

    void longLabelsKeepTheirSpace()
    {
        BtForm entry;
        entry.resize(174, 38);
        entry.setIconAndText(":/images/playlist.png", QStringLiteral("这是一个很长的插件名称 · Playlist"), 1);
        entry.show();
        QFont labelFont = entry.font();
        labelFont.setPixelSize(14);
        QVERIFY(QFontMetrics(labelFont).horizontalAdvance(entry.accessibleName()) > entry.width() - 60);
        hover(entry);
        auto* gesture = entry.findChild<QVariantAnimation*>("homeGesture");
        QVERIFY(gesture);
        entry.setHoverProgress(1.0);
        gesture->setCurrentTime(180);
        const auto label = entry.grab(QRect(48, 0, 126, 38)).toImage();
        gesture->setCurrentTime(520);
        QCOMPARE(entry.grab(QRect(48, 0, 126, 38)).toImage(), label);
    }

    void pressAndKeyboardAreImmediate()
    {
        BtForm entry;
        entry.resize(190, 38);
        entry.setIconAndText(":/images/speed.png", QStringLiteral("音乐倍速"), 123);
        entry.setActive(true);
        entry.show();
        entry.setFocus();
        QCoreApplication::processEvents();
        finishAnimations(entry);
        QSignalSpy activated(&entry, &BtForm::btClick);
        auto* tap = entry.findChild<QVariantAnimation*>("homeTap");
        QVERIFY(tap);
        QTest::mousePress(&entry, Qt::LeftButton, Qt::NoModifier, QPoint(32, 19));
        QCOMPARE(activated.count(), 1);
        QCOMPARE(activated.first().at(0).toInt(), 123);
        QCOMPARE(tap->state(), QAbstractAnimation::Running);
        tap->setCurrentTime(36);
        const auto left = entry.grab().toImage();
        QTest::mouseRelease(&entry, Qt::LeftButton);
        QTest::mouseClick(&entry, Qt::LeftButton, Qt::NoModifier, QPoint(158, 19));
        QCOMPARE(activated.count(), 2);
        tap->setCurrentTime(36);
        QVERIFY(entry.grab().toImage() != left);
        finishAnimations(entry);
        QTest::mouseClick(&entry, Qt::RightButton);
        QCOMPARE(tap->state(), QAbstractAnimation::Stopped);
        QFocusEvent tab(QEvent::FocusIn, Qt::TabFocusReason);
        QApplication::sendEvent(&entry, &tab);
        QVERIFY(!atRest(entry));
        QTest::keyClick(&entry, Qt::Key_Space);
        QCOMPARE(tap->state(), QAbstractAnimation::Running);
        QTest::keyClick(&entry, Qt::Key_Return);
        QCOMPARE(activated.count(), 4);
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, {}, true);
        QApplication::sendEvent(&entry, &repeat);
        QCOMPARE(activated.count(), 4);
        entry.hide();
        QVERIFY(atRest(entry));
        QCOMPARE(entry.hoverProgress(), 0.0);
        QCOMPARE(entry.activeProgress(), 1.0);
    }

    void sharedMarkerRetargetsAndSurvivesRemoval()
    {
        QWidget rail;
        QVBoxLayout rows(&rail);
        NavigationIndicator marker(&rail);
        auto* first = new BtForm(&rail);
        auto* middle = new BtForm(&rail);
        auto* last = new BtForm(&rail);
        for (auto* entry : {first, middle, last}) rows.addWidget(entry);
        first->setActive(true);
        rail.show();
        QCoreApplication::processEvents();
        QVERIFY(!marker.isVisible());
        QVERIFY(marker.testAttribute(Qt::WA_TransparentForMouseEvents));
        auto* slide = marker.findChild<QVariantAnimation*>("navigationSlide");
        QVERIFY(slide);
        // Simulate the host clearing all selections as it mounts a new page.
        last->setActive(true);
        first->setActive(false);
        last->setActive(false);
        last->setActive(true);
        QCoreApplication::sendPostedEvents(&marker, QEvent::MetaCall);
        QVERIFY(marker.isVisible() && marker.sliding());
        slide->setCurrentTime(60);
        const auto y = marker.geometry().center().y();
        QVERIFY(y > first->geometry().center().y() && y < last->geometry().center().y());
        last->setActive(false);
        middle->setActive(true);
        QCoreApplication::sendPostedEvents(&marker, QEvent::MetaCall);
        QCOMPARE(marker.geometry().center().y(), y);
        delete middle;
        slide->setCurrentTime(120);
        QVERIFY(!marker.isVisible() && !marker.sliding());
        first->setActive(true);
        QCoreApplication::processEvents();
        first->setActive(false);
        last->setActive(true);
        QCoreApplication::sendPostedEvents(&marker, QEvent::MetaCall);
        QVERIFY(marker.sliding());
        rail.hide();
        rail.show();
        QCoreApplication::processEvents();
        QVERIFY(!marker.isVisible() && !marker.sliding());
        QVERIFY(last->isActive());
    }

    void optInAndReducedMotion()
    {
        ThemedIconButton standard, header;
        header.setIconStem("skin");
        header.enableHomeMotion();
        header.enableHomeMotion();
        QCOMPARE(header.findChildren<QVariantAnimation*>("homeGesture").size(), 1);
        QVERIFY(!standard.findChild<QVariantAnimation*>("homeGesture"));
        header.show();
        hover(header);
        QVERIFY(!atRest(header));
        finishAnimations(header);
        qApp->setProperty("qtMusicReducedMotion", true);
        BtForm entry;
        entry.show();
        hover(header);
        hover(entry);
        QSignalSpy activated(&entry, &BtForm::btClick);
        QTest::mouseClick(&entry, Qt::LeftButton);
        QCOMPARE(activated.count(), 1);
        QCOMPARE(entry.hoverProgress(), 1.0);
        QCOMPARE(entry.activeProgress(), 1.0);
        QVERIFY(atRest(entry));
        QVERIFY(atRest(header));
        qApp->setProperty("qtMusicReducedMotion", false);
        entry.setProperty("motionDisabled", true);
        hover(entry);
        QVERIFY(atRest(entry));
    }

    void enablingReducedMotionStopsInFlightAnimations()
    {
        BtForm entry;
        entry.resize(190, 38);
        entry.setIconAndText(":/images/playlist.png", QStringLiteral("歌单"), 9);
        entry.show();
        hover(entry);
        QTest::mouseClick(&entry, Qt::LeftButton);
        auto* gesture = entry.findChild<QVariantAnimation*>("homeGesture");
        QVERIFY(gesture);
        gesture->setCurrentTime(242);
        qApp->setProperty("qtMusicReducedMotion", true);
        QTRY_VERIFY_WITH_TIMEOUT(atRest(entry), 350);
        QCOMPARE(gesture->currentTime(), 0);
        QVERIFY(entry.isActive());
        QCOMPARE(entry.activeProgress(), 1.0);
    }
};

QTEST_MAIN(HomeMotionTest)
#include "tst_homemotion.moc"
