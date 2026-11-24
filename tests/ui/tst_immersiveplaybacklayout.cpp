#include "immersiveplaybackpage.h"
#include "immersivelyricsview.h"
#include "musicslider.h"
#include "themediconbutton.h"

#include <QApplication>
#include <QLabel>
#include <QMouseEvent>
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
};

QTEST_MAIN(ImmersivePlaybackLayoutTest)
#include "tst_immersiveplaybacklayout.moc"
