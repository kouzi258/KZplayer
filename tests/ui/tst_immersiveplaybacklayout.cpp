#include "immersiveplaybackpage.h"
#include "immersivelyricsview.h"
#include "musicslider.h"
#include "themediconbutton.h"

#include <QApplication>
#include <QLabel>
#include <QMouseEvent>
#include "widgets/uimotion.h"
#include <QListWidget>
#include <QScopeGuard>
#include <QSlider>
#include <QTimer>
#include <QVariantAnimation>
#include <QSignalSpy>
#include <QTest>

class ImmersivePlaybackLayoutTest final : public QObject
{
    Q_OBJECT

private slots:
    void wideLayoutKeepsCoreRegionsUsable()
    {
        QWidget host;
        host.resize(1600, 1000);
        ImmersivePlaybackPage page(&host);
        host.show();
        page.showPage();
        QApplication::processEvents();

        const QStringList regions = {
            QStringLiteral("immersiveLyricsColumn"),
            QStringLiteral("immersiveCenterColumn"),
            QStringLiteral("immersiveTrackMeta"),
            QStringLiteral("immersiveTransportBar"),
            QStringLiteral("immersiveQueuePanel")
        };
        for (const QString& name : regions)
        {
            QWidget* region = page.findChild<QWidget*>(name);
            QVERIFY2(region, qPrintable(name));
            QVERIFY2(region->isVisible(), qPrintable(name));
            QVERIFY(page.rect().intersects(region->geometry()));
        }

        ThemedIconButton* primary = nullptr;
        const auto buttons = page.findChildren<ThemedIconButton*>();
        for (ThemedIconButton* button : buttons)
        {
            if (button->property("primaryTransport").toBool())
            {
                primary = button;
                break;
            }
        }
        QVERIFY(primary);
        QCOMPARE(primary->size(), QSize(72, 72));
    }

    void draggingProgressPublishesPreviewAndCommitsOnce()
    {
        QWidget host;
        host.resize(1200, 800);
        ImmersivePlaybackPage page(&host);
        PlaybackSnapshot snapshot;
        snapshot.hasCurrent = true;
        snapshot.durationMs = 120000;
        page.renderPlayback(snapshot);
        host.show();
        page.showPage();
        QApplication::processEvents();

        auto* slider = page.findChild<MusicSlider*>();
        QVERIFY(slider);
        QVERIFY(slider->isEnabled());
        QSignalSpy previews(&page, &ImmersivePlaybackPage::seekPreviewRequested);
        QSignalSpy commits(&page, &ImmersivePlaybackPage::seekRequested);

        const QPointF start(12, slider->height() / 2.0);
        const QPointF middle(slider->width() / 2.0, slider->height() / 2.0);
        const QPointF end(slider->width() - 12, slider->height() / 2.0);
        QMouseEvent press(QEvent::MouseButtonPress, start, Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(slider, &press);
        QMouseEvent move(QEvent::MouseMove, middle, Qt::NoButton,
                         Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(slider, &move);
        QMouseEvent release(QEvent::MouseButtonRelease, end, Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(slider, &release);

        QCOMPARE(previews.count(), 2);
        QCOMPARE(commits.count(), 1);
        QVERIFY(previews.last().first().toFloat() > 0.45F);
        QVERIFY(commits.first().first().toFloat() > 0.95F);
    }

    void lyricRowsSeekAndPrerollIsDistinctFromMissingLyrics()
    {
        QWidget host;
        host.resize(1200, 800);
        ImmersivePlaybackPage page(&host);
        host.show();
        page.showPage();
        QApplication::processEvents();

        auto* view = page.findChild<ImmersiveLyricsView*>(QStringLiteral("immersiveLyricsView"));
        auto* compact = page.findChild<QLabel*>(QStringLiteral("immersiveCompactLyric"));
        QVERIFY(view);
        QVERIFY(compact);
        QSignalSpy seeks(&page, &ImmersivePlaybackPage::lyricSeekRequested);

        ImmersiveLyricsSnapshot lyrics;
        lyrics.hasLyrics = true;
        lyrics.currentTimeMs = -1;
        lyrics.nextLines = {QStringLiteral("First"), QStringLiteral("Second")};
        lyrics.lineTimes = {-1, -1, -1, 1000, 2000};
        page.renderLyrics(lyrics);
        QCOMPARE(compact->text(), QStringLiteral("歌词即将开始"));

        const qreal rowHeight = qBound<qreal>(50.0, view->height() / 7.2, 76.0);
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier,
                          QPoint(view->width() / 2, int(view->height() * .5 + rowHeight)));
        QCOMPARE(seeks.size(), 1);
        QCOMPARE(seeks.first().first().toLongLong(), 1000);

        lyrics.currentTimeMs = 1000;
        lyrics.currentLine = QStringLiteral("First\n翻译");
        lyrics.nextLines = {QStringLiteral("Second")};
        lyrics.lineTimes = {-1, -1, 1000, 2000, -1};
        page.renderLyrics(lyrics);
        QCOMPARE(compact->text(), QStringLiteral("First / 翻译"));

        lyrics.hasLyrics = false;
        page.renderLyrics(lyrics);
        QCOMPARE(compact->text(), QStringLiteral("当前歌曲暂无歌词"));
    }

    void queueVolumeAndPauseDoNotDependOnTheSidebar()
    {
        QWidget host;
        host.resize(1280,768);
        ImmersivePlaybackPage page(&host);
        host.show();
        page.showPage();
        PlaybackSnapshot s;
        s.status=PlaybackStatus::Playing;
        s.hasCurrent=true;
        s.volume=56;
        page.renderPlayback(s);
        QApplication::processEvents();
        auto* toggle=page.findChild<QPushButton*>("immersiveQueueToggle");
        auto* queue=page.findChild<QWidget*>("immersiveQueuePanel");
        auto* mute=page.findChild<QPushButton*>("immersiveVolumeButton");
        auto* slider=page.findChild<QSlider*>("immersiveVolume");
        auto* art=page.findChild<QWidget*>("immersiveRecord");
        QVERIFY(toggle && queue && mute && slider && art);
        QVERIFY(queue->isHidden() && slider->isVisible());
        const auto before=art->geometry();
        s.status=PlaybackStatus::Paused;
        page.renderPlayback(s);
        QApplication::processEvents();
        QCOMPARE(art->geometry(),before);
        QSignalSpy volume(&page,&ImmersivePlaybackPage::volumeRequested);
        mute->click();
        mute->click();
        QCOMPARE(volume.size(),2);
        QCOMPARE(volume[0][0].toInt(),0);
        QCOMPARE(volume[1][0].toInt(),56);
        toggle->click();
        QVERIFY(queue->isVisible());
        auto* list=page.findChild<QListWidget*>("immersiveQueueList");
        QVERIFY(list);
        PlaybackQueueSnapshot q;
        q.revision=1;
        q.items.append(PlaybackQueueItem{});
        q.items[0].title="draft";
        page.renderQueue(q);
        q.revision++;
        q.items[0].title="final";
        page.renderQueue(q);
        QCOMPARE(list->item(0)->text(),"final");
        page.resize(820,560);
        QApplication::processEvents();
        auto* small=page.findChild<QLabel*>("immersiveCompactLyric");
        QVERIFY(small->isVisible());
        auto* transport=page.findChild<QWidget*>("immersiveTransportBar");
        QVERIFY(page.rect().contains(QRect(transport->mapTo(&page,QPoint()),transport->size())));
        toggle->click();
        QVERIFY(!small->isVisible() && !queue->isVisible());
    }

    void wordsHoldThroughSilenceAndRewindInBothLayouts()
    {
        QWidget host;
        host.resize(1260, 750);
        ImmersivePlaybackPage page(&host);
        host.show();
        page.showPage();
        QApplication::processEvents();
        auto* view = page.findChild<ImmersiveLyricsView*>();
        auto* compact = page.findChild<QLabel*>("immersiveCompactLyric");
        QVERIFY(view && compact && view->isVisible());
        ImmersiveLyricsSnapshot line;
        line.hasLyrics = true;
        line.currentTimeMs = 1000;
        line.currentLine = QStringLiteral("Blue moon\n月色");
        line.lineTimes = {-1, -1, 1000, 4000, -1};
        line.words = {{0, 4, 1100, 1300}, {5, 4, 2700, 3600}};
        page.renderLyrics(line);
        const auto frame = [&](QWidget* target, qint64 at) {
            view->setPlayback(at, 5000, false);
            return target->grab().toImage();
        };
        for (QWidget* target : {static_cast<QWidget*>(view), static_cast<QWidget*>(compact)}) {
            if (target == compact) {
                page.resize(630, 670);
                QApplication::processEvents();
                QVERIFY(compact->isVisible() && !view->isVisible());
            }
            const auto first = frame(target, 1000);
            const auto gap = frame(target, 1400);
            QVERIFY(gap != first);
            QCOMPARE(frame(target, 2550), gap);
            QVERIFY(frame(target, 3620) != gap);
            QCOMPARE(frame(target, 1410), gap);
            QCOMPARE(frame(target, 1000), first);
            view->setPlayback(1290, 5000, true, 1.5);
            auto* sweep = page.findChild<QTimer*>("lyricSweep");
            QVERIFY(sweep);
            if (UiMotion::enabled(target))
                QVERIFY(sweep->isActive());
            view->setPlayback(1290, 5000, false);
            QVERIFY(!sweep->isActive());
        }
    }

    void timedModeIsOptionalAndPlainLrcNeverShowsTheSwitch()
    {
        QWidget host;
        host.resize(1080, 670);
        ImmersivePlaybackPage page(&host);
        host.show();
        page.showPage();
        QApplication::processEvents();
        auto* mode = page.findChild<QPushButton*>("immersiveLyricMode");
        auto* view = page.findChild<ImmersiveLyricsView*>();
        QVERIFY(mode && view);
        QVERIFY(!mode->isVisible());
        ImmersiveLyricsSnapshot line;
        line.hasLyrics = true;
        line.currentTimeMs = 1200;
        line.currentLine = "Across the lake";
        line.lineTimes = {-1, -1, 1200, 4400, -1};
        page.renderLyrics(line);
        QVERIFY(!mode->isVisible());
        view->setPlayback(1470, 7000, false);
        line.words = {{0, 6, 1200, 1350}, {7, 8, 3100, 4300}};
        line.hasWordTiming = true;
        page.renderLyrics(line);
        QVERIFY(mode->isVisible() && mode->isChecked());
        const auto timed = view->grab().toImage();
        mode->click();
        QVERIFY(!mode->isChecked());
        QVERIFY(view->grab().toImage() != timed);
        mode->click();
        QCOMPARE(view->grab().toImage(), timed);
        line.words.clear();
        page.renderLyrics(line);
        QVERIFY(mode->isVisible()); // mixed track, currently in a plain verse
        line.hasWordTiming = false;
        page.renderLyrics(line);
        QVERIFY(!mode->isVisible());
    }

    void timedLineCrossesBetweenBackendSamplesAndFreezesOnPause()
    {
        ImmersiveLyricsView view;
        view.resize(520, 620);
        view.show();
        QCoreApplication::processEvents();
        if (!UiMotion::enabled(&view))
            QSKIP("Animations disabled by the platform");
        ImmersiveLyricsSnapshot start;
        start.hasLyrics = true;
        start.currentTimeMs = -1;
        start.nextLines = {"Signal"};
        start.nextTimed = true;
        start.lineTimes = {-1, -1, -1, 1050, 3000};
        view.renderLyrics(start);
        QSignalSpy boundaries(&view, &ImmersiveLyricsView::timedLineReached);
        auto* sweep = view.findChild<QTimer*>("lyricSweep");
        QVERIFY(sweep);
        view.setPlayback(200, 5000, true, .5);
        QVERIFY(!sweep->isActive());
        view.setPlayback(200, 5000, true, 2.);
        QVERIFY(sweep->isActive());
        QTRY_COMPARE_WITH_TIMEOUT(boundaries.size(), 1, 1150);
        QVERIFY(boundaries.first().at(0).toLongLong() >= 1050);
        QTRY_VERIFY_WITH_TIMEOUT(!sweep->isActive(), 850);
        QCOMPARE(boundaries.size(), 1);
        view.setPlayback(980, 5000, false);
        QVERIFY(!sweep->isActive());
        view.setPlayback(980, 5000, true);
        view.hide();
        QVERIFY(!sweep->isActive());
    }

    void sameTextCanSwitchBetweenLineAndWordTiming()
    {
        ImmersiveLyricsView view;
        view.resize(500, 620);
        view.show();
        QCoreApplication::processEvents();
        ImmersiveLyricsSnapshot line;
        line.hasLyrics = true;
        line.currentTimeMs = 1000;
        line.lineTimes = {-1, -1, 1000, 4000, -1};
        line.currentLine = "Between two shores";
        view.renderLyrics(line);
        const auto frame = [&](int ms) {
            view.setPlayback(ms, 5000, false);
            return view.grab().toImage();
        };
        const auto regular = frame(1500);
        if (UiMotion::enabled(&view))
            QVERIFY(frame(2500) != regular);
        line.words = {{0, 7, 1100, 1300}, {8, 10, 3000, 3400}};
        view.renderLyrics(line);
        const auto held = frame(1500);
        QCOMPARE(frame(2500), held);
        QVERIFY(held != regular);
        const auto saved = qApp->property("qtMusicReducedMotion");
        const auto reset = qScopeGuard([saved] { qApp->setProperty("qtMusicReducedMotion", saved); });
        qApp->setProperty("qtMusicReducedMotion", true);
        QCOMPARE(frame(1150), held);
        QVERIFY(frame(3100) != held);
        QVERIFY(!view.findChild<QTimer*>("lyricSweep")->isActive());
    }

    void previousLineKeepsItsColorOnTheFirstScrollFrame()
    {
        ImmersiveLyricsView view;
        view.resize(552, 646);
        view.show();
        QCoreApplication::processEvents();
        if (!UiMotion::enabled(&view)) QSKIP("Animations disabled by the platform");
        ImmersiveLyricsSnapshot line;
        line.hasLyrics = true;
        line.currentLine = "Letters by the lake";
        line.currentTimeMs = 1000;
        line.previousLines = {"", ""};
        line.nextLines = {"Next", "Last"};
        line.lineTimes = {-1, -1, 1000, 2000, 3000};
        view.setPlayback(1999, 4500, false);
        view.renderLyrics(line);
        const QRect focus(38, view.height() / 2 - 45, view.width() - 54, 90);
        const QImage before = view.grab(focus).toImage();
        line.currentTimeMs = 2000;
        line.previousLines = {"", line.currentLine};
        line.currentLine = "Next";
        line.nextLines = {"Last", ""};
        line.lineTimes = {-1, 1000, 2000, 3000, -1};
        view.renderLyrics(line);
        auto* transition = view.findChild<QVariantAnimation*>("lyricScroll");
        QVERIFY(transition);
        transition->pause();
        transition->setCurrentTime(0);
        QCOMPARE(view.grab(focus).toImage(), before);
        transition->setCurrentTime(transition->duration() / 2);
        QVERIFY(view.grab(focus).toImage() != before);
    }

    void timedRowsCanBeClickedMidScrollAndMotionStops()
    {
        QWidget host;
        host.resize(1260,750);
        ImmersivePlaybackPage page(&host);
        host.show();
        page.showPage();
        PlaybackSnapshot playing;
        playing.status=PlaybackStatus::Playing;
        playing.hasCurrent=true;
        playing.positionMs=1000;
        page.renderPlayback(playing);
        QApplication::processEvents();
        auto* view=page.findChild<ImmersiveLyricsView*>();
        auto* spin=page.findChild<QTimer*>("recordSpin");
        auto* sweep=page.findChild<QTimer*>("lyricSweep");
        auto* scroll=page.findChild<QVariantAnimation*>("lyricScroll");
        QVERIFY(view && spin && sweep && scroll);
        QSignalSpy seeks(view,&ImmersiveLyricsView::lineSeekRequested);
        ImmersiveLyricsSnapshot s;
        s.hasLyrics=true;
        s.currentLine="A";
        s.currentTimeMs=1000;
        s.previousLines={"","",""};
        s.nextLines={"B","C","D"};
        s.lineTimes={-1,-1,-1,1000,2000,3000,4000};
        page.renderLyrics(s);
        s.currentTimeMs=2000;
        s.currentLine="B";
        s.previousLines={"","","A"};
        s.nextLines={"C","D","E"};
        s.lineTimes={-1,-1,1000,2000,3000,4000,5000};
        page.renderLyrics(s);
        const auto oldMotion=qApp->property("qtMusicReducedMotion");
        const auto reset=qScopeGuard([oldMotion]{qApp->setProperty("qtMusicReducedMotion",oldMotion);});
        if (UiMotion::enabled(view)) {
            QVERIFY(spin->isActive());
            QCOMPARE(scroll->state(),QAbstractAnimation::Running);
            scroll->setCurrentTime(35);
            QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,view->rect().center());
            QCOMPARE(seeks.size(),1);
            QCOMPARE(seeks.takeFirst()[0].toLongLong(),1000);
        }
        qApp->setProperty("qtMusicReducedMotion",true);
        QCOMPARE(scroll->state(),QAbstractAnimation::Stopped);
        QVERIFY(!spin->isActive() && !sweep->isActive());
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,view->rect().center());
        QCOMPARE(seeks.size(),1);
        QCOMPARE(seeks.takeFirst()[0].toLongLong(),2000);
        qApp->setProperty("qtMusicReducedMotion",false);
        page.hidePage();
        QVERIFY(!spin->isActive() && !sweep->isActive());
    }
};

QTEST_MAIN(ImmersivePlaybackLayoutTest)
#include "tst_immersiveplaybacklayout.moc"
