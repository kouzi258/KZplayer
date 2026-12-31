#include "widgets/musicfeedback.h"
#include "themeruntime.h"

#include <QApplication>
#include <QDialog>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTest>
#include <QTimer>
#include <QToolButton>

using namespace MusicFeedback;

class MusicFeedbackTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { QtMusicTheme::applyTheme(*qApp,QtMusicTheme::defaultTheme()); }

    void noticesDoNotTakeFocusAndFollowTheirWindow()
    {
        QWidget host;
        QLineEdit editor(&host);
        host.resize(800,560);
        host.show();
        editor.setFocus();
        QTRY_COMPARE(QApplication::focusWidget(),&editor);
        notify(&editor,"Done","One");
        notify(&editor,"Done","Two");
        const auto matches = host.findChildren<QWidget*>("musicNotice");
        QCOMPARE(matches.size(),1);
        auto* current=matches.first();
        QCOMPARE(current->accessibleDescription(),"Two");
        QVERIFY(!current->isWindow());
        QCOMPARE(QApplication::focusWidget(),&editor);
        host.resize(326,440);
        QVERIFY(host.rect().contains(current->geometry()));
        QPointer<QWidget> guard(current);
        current->findChild<QToolButton*>("dismissNotice")->click();
        QTRY_VERIFY(!guard);
    }

    void importPreventsFlickerAndCancelsOnce()
    {
        QWidget host;
        host.resize(830, 534);
        host.show();
        int calls=0;
        auto cancel=[&]{++calls;return true;};
        auto* fast=new ImportStatus(&host,cancel);
        fast->finish();
        QTest::qWait(320);
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY(!host.findChild<QWidget*>("musicScrim"));
        auto* slow=new ImportStatus(&host,cancel);
        slow->updateProgress(6,12);
        QTRY_VERIFY(QApplication::activeModalWidget());
        auto* sheet=QApplication::activeModalWidget();
        QPointer<QWidget> scrim = host.findChild<QWidget*>("musicScrim");
        QVERIFY(scrim && scrim->isVisible() && !scrim->isWindow());
        QVERIFY(scrim->testAttribute(Qt::WA_TransparentForMouseEvents));
        host.resize(750, 482);
        QCOMPARE(scrim->geometry(), host.rect());
        auto* bar=sheet->findChild<QProgressBar*>();
        QVERIFY(bar);
        QCOMPARE(bar->value(),6);
        QCOMPARE(bar->maximum(),12);
        QTest::keyClick(sheet,Qt::Key_Escape);
        QTest::keyClick(sheet,Qt::Key_Escape);
        QCOMPARE(calls,1);
        slow->finish();
        QVERIFY(scrim.isNull());
        QVERIFY(!QApplication::activeModalWidget());
    }

    void deleteDefaultsToSafetyAndCancelReturnsNoInput()
    {
        auto key=[](Qt::Key k){
            QTimer::singleShot(10,qApp,[k]{
                if (auto* w=QApplication::activeModalWidget()) QTest::keyClick(w,k);
            });
        };
        key(Qt::Key_Return);
        QVERIFY(!confirm(nullptr,"Delete","Really?","Delete",true));
        key(Qt::Key_Escape);
        bool ok=true;
        QVERIFY(text(nullptr,"Edit","Name","old",&ok).isEmpty());
        QVERIFY(!ok);
        key(Qt::Key_Return);
        QCOMPARE(choose(nullptr,"Choose","Which?",{"A","B"},&ok),"A");
        QVERIFY(ok);
    }
};

QTEST_MAIN(MusicFeedbackTest)
#include "tst_musicfeedback.moc"
