#include "immersiveplaybackpage.h"
#include "themediconbutton.h"

#include <QApplication>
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
};

QTEST_MAIN(ImmersivePlaybackLayoutTest)
#include "tst_immersiveplaybacklayout.moc"
