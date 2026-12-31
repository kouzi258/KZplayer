#include "plugins/admin/adminpage.h"
#include "plugins/upload/uploadmodulepage.h"
#include "plugins/mailbox/mailboxmodulepage.h"
#include "plugins/online_music/onlinemusicpage.h"
#include "plugins/online_music/accountpanel.h"
#include "plugins/lan_library/lanlibrarypage.h"
#include "plugins/mv_player/mvplayerpage.h"
#include "library_core/librarycore.h"
#include "library_core/libraryplaylistbridge.h"
#include "library_core/mvlibrarybridge.h"
#include "music_commands/musiccommandruntime.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/IPluginWidget.h"
#include "interface/IPlaybackRate.h"
#include "interface/IPhonePlayback.h"
#include "interface/PluginCapabilities.h"
#include "plugincore.h"
#include "tests/assistant_voice/testvoicebus.h"
#include "themeruntime.h"
#include "qtmusicshell.h"
#include "listitembox.h"
#include "widgets/pagetransitioncontroller.h"
#include <QApplication>
#include <QButtonGroup>
#include <QDir>
#include <QDialog>
#include <QEnterEvent>
#include <QFile>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLayout>
#include <QPluginLoader>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTabWidget>
#include <QTest>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QVariantAnimation>

class AuditLan final : public QObject, public ILanLibraryService {
    Q_OBJECT
    Q_INTERFACES(ILanLibraryService)
public:
    LanLibrarySnapshot value;
    LanLibrarySnapshot lanLibrarySnapshot() const override { return value; }
    bool acceptingRequests() const override { return true; }
    void startDiscovery() override {}
    void addManualAddress(const QString&) override {}
    void setActiveServer(const QString&) override {}
    void connectToServer(const QString&) override {}
    void pair(const QString&,const QString&,bool) override {}
    void forget(const QString&) override {}
    void synchronize(const QString&) override {}
    void setPreferredQualityProfile(const QString&) override {}
    QMetaObject::Connection observeLanLibrary(QObject*,std::function<void(const LanLibrarySnapshot&)>) override { return {}; }
};
class AuditPhone final : public QObject, public IPhonePlayback {
    Q_OBJECT
    Q_INTERFACES(IPhonePlayback)
public:
    QJsonObject dispatch(const QJsonObject&) override { return {}; }
    QString localAudioPath(const QString&) override { return {}; }
};
class AuditPlaybackRate final : public QObject, public IPlaybackRate {
    Q_OBJECT
    Q_INTERFACES(IPlaybackRate)
public:
    double playbackRate() const override { return currentRate; }
    bool setPlaybackRate(double rate) override { currentRate = rate; return true; }
private:
    double currentRate = 1.0;
};
class AuditHost final : public QObject, public IBasePlugin, public IHostCapabilityProvider, public IThemeManager {
    Q_OBJECT
    Q_INTERFACES(IBasePlugin IHostCapabilityProvider IThemeManager)
public:
    QHash<QString,QObject*> capabilities;
    BasicConfigManager config;
    TestVoiceBus bus;
    AuditHost() { config.set("DesktopPet/v1/visible",false); }
    QObject* hostCapability(const QString& id) const override { return capabilities.value(id); }
    QString name() const override { return "Layout audit"; }
    QString version() const override { return "1.0.0"; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return const_cast<TestVoiceBus*>(&bus); }
    IConfigManager* configManager() const override { return const_cast<BasicConfigManager*>(&config); }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return const_cast<AuditHost*>(this); }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
    QString currentTheme() const override { return ThemeRuntime::instance().current().themeId; }
    void setTheme(const QString& id) override { ThemeRuntime::instance().apply(*qApp,QtMusicTheme::themeById(id)); }
    QStringList availableThemes() const override { return QtMusicTheme::availableThemeIds(); }
    ThemeSnapshot currentSnapshot() const override { return ThemeRuntime::instance().current(); }
    QVariant token(const QString& name,const QVariant& fallback={}) const override { return ThemeRuntime::instance().token(name,fallback); }
    QString loadFile(const QString&) const override { return {}; }
    void registerWidget(const QString&,QWidget* widget) override { ThemeRuntime::instance().registerWidget(widget); }
};
class LoadedAuditPlugin {
public:
    QPluginLoader loader;
    IBasePlugin* plugin = nullptr;
    explicit LoadedAuditPlugin(const QString& file) {
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(file);
    }
    ~LoadedAuditPlugin() { if (plugin) { plugin->cleanup(); plugin->setCore(nullptr); } loader.unload(); }
};

static QList<HostMediaTrack> sampleCatalog()
{
    QList<HostMediaTrack> songs;
    const QStringList titles={"落日航线","松林深处","北岸的风","飞鸟与信笺","隧道尽头的海",
        "四月来电","雪夜的窗","雨停在第七站","夜空下的旋律 · 海边录音室特别现场（未剪辑版）"};
    const QStringList artists={"南山电台","迟屿","岛屿公路","橘子灯","云间乐队","白檀","拾光","远行者","青禾 / 南山电台"};
    const QStringList albums={"橙色地平线","山间来信","小城夜游","归巢","潮汐手记","候鸟","冬日漫游","下一场雨","此夜现场"};
    for (int i=0;i<titles.size();++i) {
        HostMediaTrack song;
        song.requestContextId="home";
        song.mediaId=QString::number(i);
        song.title=titles[i]; song.artist=artists[i]; song.album=albums[i];
        song.quality=i%3==1?"AAC":"FLAC";
        songs.append(song);
    }
    return songs;
}

class PluginLayoutAuditTest final : public QObject {
    Q_OBJECT
    QJsonArray m_report;
    QString m_output;
    QStringList m_failures;
    // Always render the widget. Persist successful frames only for an explicit
    // visual review, and keep the offending frame on a layout regression.
    bool capturePage(QWidget& widget, const QString& name, const QJsonArray& issues,
                     QJsonObject details) {
        const auto frame = widget.grab();
        if (frame.isNull()) return false;
        if (m_output.isEmpty() && issues.isEmpty()) return true;
        const auto dir = m_output.isEmpty()
            ? QCoreApplication::applicationDirPath() + "/plugin-ui-failures" : m_output;
        const auto image = dir + "/" + name + ".png";
        if (!QDir().mkpath(dir) || !frame.save(image)) return false;
        if (m_output.isEmpty()) qWarning() << "Layout failure saved to" << image;
        details.insert("issues",issues);
        details.insert("image",image);
        m_report.append(details);
        return true;
    }
    void capture(QWidget& page,const QString& id,bool scrollToBottom=false) {
        const QVariant previousMotion=qApp->property("qtMusicReducedMotion");
        qApp->setProperty("qtMusicReducedMotion",true);
        const auto restoreMotion=qScopeGuard([previousMotion] { qApp->setProperty("qtMusicReducedMotion",previousMotion); });
        page.setProperty("pluginPage",true);
        ThemeRuntime::instance().registerWidget(&page);
        for (const QString& theme : {QString("studio_light"),QString("stage_dark")}) {
            ThemeRuntime::instance().apply(*qApp,QtMusicTheme::themeById(theme));
            if (page.objectName()=="themeSwitcherPage") {
                for (auto* choice : page.findChildren<QPushButton*>("themeChoiceButton"))
                    if (choice->property("themeId").toString()==theme) { choice->click(); QVERIFY(choice->isChecked()); }
            }
            for (const QSize size : {QSize(1024,680),QSize(720,480)}) {
                page.resize(size); page.show(); QCoreApplication::processEvents();
                // Resize handlers may defer reflow until the viewport has its
                // final geometry. Capture the settled layout, including timers.
                QTest::qWait(20);
                if (id=="online-tracks") {
                    auto* table=page.findChild<QTableView*>("onlineMusicTable"); QVERIFY(table);
                    QVERIFY(table->columnWidth(0)>=140);
                }
                if (id=="lan-online") {
                    auto* table=page.findChild<QTableView*>("trackTable"); QVERIFY(table);
                    QVERIFY(table->columnWidth(0)>=120);
                }
                if (scrollToBottom) {
                    auto* scroll=qobject_cast<QScrollArea*>(&page);
                    if (!scroll) scroll=page.findChild<QScrollArea*>();
                    QVERIFY(scroll);
                    scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
                    QCoreApplication::processEvents();
                }
                const QString name=QString("%1-%2-%3x%4").arg(id,theme).arg(size.width()).arg(size.height());
                QJsonArray issues;
                if (id=="mv-player") {
                    auto* time=page.findChild<QLabel*>("mvTime"); QVERIFY(time);
                    if (time->width()<time->sizeHint().width()) {
                        const QString issue="video time label clipped";
                        issues.append(issue); m_failures.append(name+": "+issue);
                    }
                }
                if (id=="playlist") {
                    auto* card=page.findChild<QWidget*>("playlistCard");
                    auto* add=page.findChild<QWidget*>("playlistAddCard");
                    QVERIFY(card && add);
                    if (card->geometry().top()!=add->geometry().top()) {
                        const QString issue="playlist cards failed to reflow into the available row";
                        issues.append(issue); m_failures.append(name+": "+issue);
                    }
                }
                if (page.width()>size.width()+1 || page.height()>size.height()+1) {
                    const QString issue=QString("requested %1x%2, forced to %3x%4").arg(size.width()).arg(size.height()).arg(page.width()).arg(page.height());
                    issues.append(issue); m_failures.append(name+": "+issue);
                }
                for (auto* button : page.findChildren<QPushButton*>()) {
                    if (!button->isVisibleTo(&page) || button->text().isEmpty()) continue;
                    if (button->width()+2<button->minimumSizeHint().width()) {
                        const QString issue=QString("button clipped: %1").arg(button->objectName().isEmpty()?button->text():button->objectName());
                        issues.append(issue); m_failures.append(name+": "+issue);
                    }
                }
                QVERIFY2(capturePage(page,name,issues,{{"surface",id},{"theme",theme},
                    {"width",size.width()},{"height",size.height()},
                    {"actualWidth",page.width()},{"actualHeight",page.height()}}),qPrintable(name));
                page.hide();
            }
        }
    }
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("QtMusicUiAudit");
        m_output=qEnvironmentVariable("QTMUSIC_PLUGIN_UI_REVIEW_DIR");
        if (!m_output.isEmpty()) QVERIFY(QDir().mkpath(m_output));
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/msyh.ttc"));
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/simsun.ttc"));
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/georgia.ttf"));
    }
    void catalogMotionFollowsFocusAndVisibility() {
        const auto before=qApp->property("qtMusicReducedMotion");
        const auto restore=qScopeGuard([before]{qApp->setProperty("qtMusicReducedMotion",before);});
        qApp->setProperty("qtMusicReducedMotion",false);
        ThemeRuntime::instance().apply(*qApp,QtMusicTheme::themeById("studio_light"));
        OnlineMusicPage page;
        AuditLan network;
        LanLibraryPage lan(&network);
        AdminPage admin;
        UploadModulePage uploads;
        page.setTracks(sampleCatalog());
        for (QWidget* view : QList<QWidget*>{&page,&lan,&admin,&uploads}) {
            ThemeRuntime::instance().registerWidget(view);
            view->resize(900,610); view->show(); QCoreApplication::processEvents();
            auto* anim=view->findChild<QVariantAnimation*>("catalogSceneMotion");
            QVERIFY(anim);
            auto* art=qobject_cast<QWidget*>(anim->parent());
            QVERIFY(art && art->isVisible());
            auto* header=art->parentWidget();
            QEvent leave(QEvent::Leave);
            QApplication::sendEvent(header,&leave);
            QCOMPARE(anim->state(),QAbstractAnimation::Stopped);
            const QPointF at=header->rect().center();
            QEnterEvent enter(at,header->mapTo(view,at),header->mapToGlobal(at));
            QApplication::sendEvent(header,&enter);
            QCOMPARE(anim->state(),QAbstractAnimation::Running);
            const auto first=art->grab().toImage();
            anim->setCurrentTime(1040);
            QVERIFY(art->grab().toImage()!=first);
            qApp->setProperty("qtMusicReducedMotion",true);
            QCOMPARE(anim->state(),QAbstractAnimation::Stopped);
            qApp->setProperty("qtMusicReducedMotion",false);
            QCOMPARE(anim->state(),QAbstractAnimation::Running);
            view->hide();
            QCOMPARE(anim->state(),QAbstractAnimation::Stopped);
        }
        page.show(); QCoreApplication::processEvents();
        auto* table=page.findChild<QTableView*>("onlineMusicTable");
        auto* pulse=page.findChild<QVariantAnimation*>("catalogHover");
        QVERIFY(table && pulse);
        QTest::mouseMove(table->viewport(),table->visualRect(table->model()->index(1,0)).center());
        QTRY_COMPARE(pulse->state(),QAbstractAnimation::Running);
        page.hide();
        QCOMPARE(pulse->state(),QAbstractAnimation::Stopped);
    }
    void recordHover() {
        const QVariant previousMotion = qApp->property("qtMusicReducedMotion");
        const auto restore = qScopeGuard([previousMotion] { qApp->setProperty("qtMusicReducedMotion", previousMotion); });
        for (const QString& theme : {QString("studio_light"), QString("stage_dark")}) {
            qApp->setProperty("qtMusicReducedMotion", false);
            ThemeRuntime::instance().apply(*qApp, QtMusicTheme::themeById(theme));
            OnlineMusicPage page;
            page.setProperty("motionDisabled", true); // Keep the whole page still during capture.
            ThemeRuntime::instance().registerWidget(&page);
            page.setError(QStringLiteral("请先在局域网音乐中连接服务器"));
            page.resize(720, 480);
            page.show();
            QCoreApplication::processEvents();
            auto* sleeve = page.findChild<QLabel*>("emptyRecordSleeve");
            QVERIFY(sleeve && sleeve->isVisible());
            auto* slide = sleeve->findChild<QVariantAnimation*>("recordSlide");
            auto* spin = sleeve->findChild<QVariantAnimation*>("recordSpin");
            QVERIFY(slide && spin);
            auto* text = page.findChild<QLabel*>("onlineMusicEmptyMessage");
            QVERIFY(text);
            const auto messageRect = text->geometry();
            const QPointF hit = sleeve->rect().center();
            QEnterEvent enter(hit, sleeve->mapTo(&page, hit), sleeve->mapToGlobal(hit));
            QEvent leave(QEvent::Leave);
            const auto closed = sleeve->grab().toImage();
            QCOMPARE(spin->state(), QAbstractAnimation::Stopped);
            QApplication::sendEvent(sleeve, &enter);
            QCOMPARE(slide->state(), QAbstractAnimation::Running);
            slide->setCurrentTime(slide->duration() / 2);
            QCOMPARE(spin->state(), QAbstractAnimation::Stopped);
            const auto middle = sleeve->grab().toImage();
            QVERIFY(middle != closed);
            QApplication::sendEvent(sleeve, &leave);
            QCOMPARE(slide->direction(), QAbstractAnimation::Backward);
            QCOMPARE(sleeve->grab().toImage(), middle);
            slide->setCurrentTime(0);
            QCOMPARE(sleeve->grab().toImage(), closed);

            // Step the actual animations for the review, independent of rendering speed.
            const QString frames = qEnvironmentVariable("QTMUSIC_RECORD_FRAMES");
            int frame = 0;
            const QRect crop(sleeve->mapTo(&page, sleeve->rect().center()) - QPoint(108,56), QSize(216,112));
            const auto saveFrame = [&] {
                const auto path = frames + "/" + theme + QString("-%1.png").arg(frame++, 3, 10, QChar('0'));
                QVERIFY(page.grab(crop).save(path));
            };
            if (!frames.isEmpty()) {
                QVERIFY(QDir().mkpath(frames));
                for (int i = 0; i < 20; ++i) saveFrame();
            }
            QApplication::sendEvent(sleeve, &enter);
            if (!frames.isEmpty())
                for (int ms = 0; ms < slide->duration(); ms += 20) { slide->setCurrentTime(ms); saveFrame(); }
            slide->setCurrentTime(slide->duration());
            QCOMPARE(spin->state(), QAbstractAnimation::Running);
            const auto exposed = sleeve->grab().toImage();
            QVERIFY(exposed != middle && exposed != closed);
            if (!frames.isEmpty())
                for (int ms = 0; ms < spin->duration(); ms += 20) { spin->setCurrentTime(ms); saveFrame(); }
            spin->setCurrentTime(spin->duration() / 4);
            QVERIFY(sleeve->grab().toImage() != exposed);
            QCOMPARE(text->geometry(), messageRect);
            spin->setCurrentTime(spin->duration());
            QApplication::sendEvent(sleeve, &leave);
            QCOMPARE(spin->state(), QAbstractAnimation::Paused);
            if (!frames.isEmpty())
                for (int ms = slide->duration(); ms > 0; ms -= 20) { slide->setCurrentTime(ms); saveFrame(); }
            slide->setCurrentTime(0);
            QCOMPARE(spin->state(), QAbstractAnimation::Stopped);
            QCOMPARE(sleeve->grab().toImage(), closed);

            QApplication::sendEvent(sleeve, &enter);
            slide->setCurrentTime(slide->duration());
            page.hide();
            QCOMPARE(spin->state(), QAbstractAnimation::Stopped);
            QCOMPARE(slide->currentTime(), 0);
            qApp->setProperty("qtMusicReducedMotion", true);
            page.show();
            QApplication::sendEvent(sleeve, &enter);
            QCOMPARE(slide->currentTime(), slide->duration());
            QCOMPARE(slide->state(), QAbstractAnimation::Stopped);
            QCOMPARE(spin->state(), QAbstractAnimation::Stopped);
            QApplication::sendEvent(sleeve, &leave);
            QCOMPARE(slide->currentTime(), 0);
        }
    }
    void productionShellAndCompactLibrary() {
        QWidget window; QtMusicShell shell; shell.setupUi(&window);
        for (auto* entry : {shell.skin, shell.mailbox, shell.pluginSettings})
            QVERIFY(entry->findChild<QVariantAnimation*>("homeGesture"));
        QVERIFY(window.findChild<QVariantAnimation*>("navigationSlide"));
        shell.local->setIconAndText(":/images/local.png",QStringLiteral("本地音乐"),4);
        shell.like->setIconAndText(":/images/like_2.png",QStringLiteral("我喜欢"),3);
        shell.recent->setIconAndText(":/images/recent.png",QStringLiteral("最近播放"),5);
        shell.rec->setIconAndText(":/images/rec.png",QStringLiteral("发现音乐"),0);
        shell.music->setIconAndText(":/images/music.png",QStringLiteral("音乐馆"),2);
        shell.radio->setIconAndText(":/images/radio.png",QStringLiteral("电台"),1);
        shell.local->setActive(true);
        shell.localPage->setCommonPageUI(QStringLiteral("本地音乐"));
        MusicList tracks;
        const QStringList titles={"在安静的午后，听一首喜欢的歌","湖心来信","晚风经过的地方","Half Past Five",
                                  "山谷回声","开往夏天的慢车","After the Rain","小小的窗台","夜航","潮水带走了什么","Atlas","风停以前"};
        const QStringList artists={"林弦","许舟","白日乐队","Elio Lane","陈南枝","五月电台"};
        const QStringList albums={"给日常留一点空白","湖心来信","夏日收音机","Sunlit Hours","远山","去往海边"};
        for (int i=0;i<titles.size();++i) {
            Music music; music.setMusicId(QString::number(i)); music.setMusicUrl(QUrl::fromLocalFile("D:/music/track.flac"));
            music.setMusicName(titles[i]); music.setMusicSinger(artists[i%artists.size()]);
            music.setMusicDuration((174 + 13 * i) * 1000);
            music.setMusicAlbum(albums[i%albums.size()]); tracks.append(music);
        }
        shell.localPage->reFresh(tracks); shell.stackedWidget->setCurrentWidget(shell.localPage);
        shell.musicName->setText(titles.first()); shell.musicSinger->setText(artists.first()+" · "+albums.first());
        const QList<QPair<QString,QString>> plugins={
            {"servers","局域网音乐"},{"upload","上传音乐"},{"playlist","歌单"},{"mv","在线 MV"},
            {"spectrum","音乐可视化"},{"assistant","音乐助手"},{"speed","音乐倍速"},{"skin","主题中心"}};
        BtForm* last=nullptr;
        for (const auto& [stem,name]:plugins) {
            auto* entry=new BtForm(shell.myMusicPluginHost);
            entry->setIconAndText(QStringLiteral(":/images/%1.png").arg(stem),name,10);
            shell.myMusicPluginLayout->addWidget(entry); last=entry;
        }
        auto* scroll=window.findChild<QScrollArea*>("navigationScroll"); QVERIFY(scroll);
        for (const QString& theme:{QString("studio_light"),QString("stage_dark"),QString("warm_paper")}) {
            ThemeRuntime::instance().apply(*qApp,QtMusicTheme::themeById(theme));
            for (const QSize size:{QSize(1100,700),QSize(1280,800),QSize(1600,1000)}) {
                window.resize(size); window.show(); QTest::qWait(30);
                QCOMPARE(window.size(),size);
                auto* banner = shell.localPage->findChild<QFrame*>("libraryPageHeader");
                QVERIFY(banner);
                const auto backdrop = banner->grab().toImage();
                const auto paper = backdrop.pixelColor(qRound(12 * backdrop.devicePixelRatio()), backdrop.height()/2);
                if (theme == "stage_dark") QVERIFY(paper.lightness() < 110);
                if (theme == "studio_light") QVERIFY(paper.lightness() > 180);
                QVERIFY(shell.lineEdit->width()>=200);
                scroll->ensureWidgetVisible(last); QCoreApplication::processEvents();
                QVERIFY(scroll->viewport()->rect().contains(last->mapTo(scroll->viewport(),last->rect().center())));
                scroll->verticalScrollBar()->setValue(0);
                const auto trackRows = shell.localPage->findChildren<ListItemBox*>();
                bool sawVisibleRow = false;
                for (auto* row : trackRows) {
                    if (!row->isVisible()) continue;
                    sawVisibleRow = true;
                    auto* actions=row->findChild<QWidget*>("trackRowActions"); QVERIFY(actions);
                    auto* list=shell.localPage->findChild<QListView*>("libraryMusicList"); QVERIFY(list);
                    QVERIFY2(row->width()<=list->viewport()->width(),qPrintable(QString("%1 %2: row %3 viewport %4").arg(theme).arg(size.width()).arg(row->width()).arg(list->viewport()->width())));
                    QVERIFY(row->rect().contains(actions->geometry()));
                    auto* title=row->findChild<QLabel*>("trackRowTitle"); QVERIFY(title && title->width()>=70);
                }
                QVERIFY(sawVisibleRow);
                const QString name=QString("shell-%1-%2x%3").arg(theme).arg(size.width()).arg(size.height());
                QVERIFY(capturePage(window,name,{},{{"surface","shell"},{"theme",theme},
                    {"width",size.width()},{"height",size.height()}}));
            }
        }
        ThemeRuntime::instance().apply(*qApp,QtMusicTheme::themeById("studio_light"));
        window.resize(1280,800);
        MusicList noTracks;
        shell.localPage->reFresh(noTracks);
        QCoreApplication::processEvents();
        QVERIFY(!window.grab().isNull());
        if (!m_output.isEmpty()) QVERIFY(window.grab().save(m_output+"/shell-empty.png"));
        shell.localPage->reFresh(tracks);
        shell.likePage->setCommonPageUI(QStringLiteral("我喜欢"));
        shell.likePage->setMusicListType(LIKE_PAGE);
        shell.likePage->reFresh(tracks);
        shell.local->setActive(false);
        shell.like->setActive(true);
        shell.stackedWidget->setCurrentWidget(shell.likePage);
        auto* motion=shell.stackedWidget->findChild<PageTransitionController*>("pageTransitions",Qt::FindDirectChildrenOnly);
        QVERIFY(motion && motion->isRunning());
        QTest::qWait(20);
        const QImage entering=window.grab().toImage();
        QVERIFY(!entering.isNull());
        if (!m_output.isEmpty()) QVERIFY(entering.save(m_output+"/transition-entering.png"));
        QTest::qWait(45);
        if (!m_output.isEmpty()) QVERIFY(window.grab().save(m_output+"/transition-middle.png"));
        QTRY_VERIFY_WITH_TIMEOUT(!motion->isRunning(),1000);
        const QImage settled=window.grab().toImage();
        QVERIFY(!settled.isNull());
        if (!m_output.isEmpty()) QVERIFY(settled.save(m_output+"/transition-complete.png"));
        QVERIFY(entering != settled);
        // Export real frames for a replayable visual review (no synthesized
        // interpolation). The browser gallery can loop this navigation.
        shell.stackedWidget->setCurrentWidget(shell.recPage);
        for (int frame = 0; !m_output.isEmpty() && frame < 20; ++frame) {
            QVERIFY(window.grab().save(m_output + QString("/motion-%1.png").arg(frame, 2, 10, QChar('0'))));
            QTest::qWait(16);
        }
        QTRY_VERIFY_WITH_TIMEOUT(!motion->isRunning(), 1000);
        qApp->setProperty("qtMusicReducedMotion",true);
        shell.local->setActive(false); QCOMPARE(shell.local->activeProgress(),0.0);
        QSignalSpy activated(shell.local,&BtForm::btClick);
        shell.local->setFocus(); QTest::keyClick(shell.local,Qt::Key_Return);
        QCOMPARE(activated.count(),1); QCOMPARE(shell.local->activeProgress(),1.0);
        qApp->setProperty("qtMusicReducedMotion",false);
        window.hide();
        CommonPage compact; compact.setCommonPageUI(QStringLiteral("本地音乐"));
        compact.reFresh(tracks); capture(compact,"library");
        MusicList empty; compact.reFresh(empty); capture(compact,"library-empty");
        QVERIFY(compact.findChild<QLabel*>("libraryEmptyState")->isVisibleTo(&compact));
        auto* importButton = compact.findChild<QPushButton*>("libraryImport");
        QVERIFY(importButton && importButton->isVisibleTo(&compact));
        QSignalSpy imports(&compact, &CommonPage::importRequested);
        importButton->click();
        QCOMPARE(imports.count(), 1);
        compact.setMusicListType(LIKE_PAGE);
        QVERIFY(importButton->isHidden());
    }
    void allPluginSurfaces() {
        QTemporaryDir directory; LibraryCore library; LibraryOpenOptions options; options.databasePath=directory.filePath("library.db"); QVERIFY(library.open(options).isReady());
        // Reuses the public render seams and seeded snapshots used by the old
        // account-inbox-check preview, without a live server or user database.
        AccountSessionSnapshot account; account.userId="audit"; account.displayName=QStringLiteral("音乐爱好者 · 测试账户"); account.state=AccountSessionState::SignedIn;
        account.serverId="home-music-server"; account.roles={"user","admin"};
        { AccountPanel page; page.setServerId(account.serverId); page.render({},{}); capture(page,"account-login");
          page.setRegistrationAvailable(true); page.findChild<QPushButton*>("accountRegisterButton")->click();
          auto* registration=page.findChild<QDialog*>("accountRegistrationDialog"); QVERIFY(registration);
          capture(*registration,"account-register"); registration->reject();
          page.render(account,{}); capture(page,"account-signed-in"); }
        { OnlineMusicPage page; page.setTracks({}); capture(page,"online-empty");
          auto* empty = page.findChild<QWidget*>("onlineMusicEmpty");
          auto* table = page.findChild<QTableView*>("onlineMusicTable");
          QVERIFY(empty && !empty->isHidden() && table && table->isHidden());
          page.setError(QStringLiteral("请先在局域网音乐中连接服务器"));
          auto* panel=new AccountPanel; page.setAccountPanel(panel);
          capture(page,"online-disconnected");
          QVERIFY(!empty->isHidden() && table->isHidden());
          panel->setServerId(account.serverId,"家里的音乐服务器");
          panel->render(account,{});
          page.setTracks(sampleCatalog());
          page.setFavoriteIds({"1","3"});
          page.setTrackIndicators({"0"},{"2"},{});
          page.setMvAssets({"0","2"});
          QVERIFY(empty->isHidden() && !table->isHidden());
          capture(page,"online-tracks");
          panel->render({},{});
          panel->setRegistrationAvailable(true);
          capture(page,"online-sign-in"); }
        { MailboxModulePage page; page.render(MailboxPageSnapshot{}); capture(page,"mailbox-empty");
          MailboxPageSnapshot snapshot; snapshot.accountId=account.userId; snapshot.accountName=account.displayName;
          SyncedInboxMessage message; message.messageId="message"; message.accountId=account.userId;
          message.title=QStringLiteral("音乐上传审核通过：夜空下的旋律"); message.body=QStringLiteral("你的歌曲已经加入音乐馆。\n\n可以在这里查看审核结果、归档消息，并管理当前账户的通知。");
          message.category="upload_approved"; message.sender=QStringLiteral("音乐馆管理员"); message.receivedAt="2026-10-19T08:00:00Z";
          snapshot.messages={message}; page.render(snapshot); page.selectMessage(message.messageId); capture(page,"mailbox-message"); }
        { UploadModulePage page; capture(page,"upload-signed-out"); page.renderAccount(account);
          page.setSelectedFile(QStringLiteral("D:/我的音乐/精选专辑/夜空下的旋律.flac"));
          page.renderTasks({{"task-1",QStringLiteral("D:/我的音乐/精选专辑/夜空下的旋律.flac"),10485760,20971520,{},"uploading",{},{}},
                            {"task-2",QStringLiteral("D:/我的音乐/午后钢琴.mp3"),8388608,8388608,"upload-2","pending_review",{},{}}});
          capture(page,"upload-tasks");
          auto* scroll=page.findChild<QScrollArea*>("uploadPageScroll"); QVERIFY(scroll);
          capture(page,"upload-tags",true); }
        { AdminPage page; ServerAdministrationSnapshot snapshot; page.render(snapshot); capture(page,"admin-unavailable");
          snapshot.authorized=true; snapshot.initialized=true; snapshot.statusKnown=true; snapshot.serverId=account.serverId;
          snapshot.capabilities={"upload-review","users","user-create","devices","device-revoke"}; snapshot.statusMessage=QStringLiteral("已连接，可管理用户、设备与音乐审核。");
          snapshot.users={{"user","listener",QStringLiteral("音乐爱好者"),{"user"},false}};
          snapshot.devices={{"device",QStringLiteral("客厅电脑"),"2026-10-19T08:00:00Z",false}};
          snapshot.uploads={{"upload","listener",QStringLiteral("夜空下的旋律.flac"),20971520,"2026-10-19T08:00:00Z","pending_review",{}}};
          page.render(snapshot); capture(page,"admin-authorized");
          auto* tabs=page.findChild<QTabWidget*>("adminManagementTabs");
          if (tabs) {
              tabs->setCurrentIndex(2); capture(page,"admin-accounts");
              page.findChild<QPushButton*>("adminToggleCreateUser")->click(); capture(page,"admin-create-user");
              for (auto* nested : page.findChildren<QTabWidget*>()) if (nested!=tabs) nested->setCurrentIndex(1);
              capture(page,"admin-devices");
          }
          MusicTagServiceSnapshot tags; tags.canModerate=true;
          MusicTagProposalView tag; tag.proposalId="tag"; tag.title=QStringLiteral("轻爵士"); tag.uploadId="upload"; tag.proposerAccountId="listener";
          tags.pendingProposals={tag}; page.renderTags(tags,true);
          if (tabs) tabs->setCurrentIndex(1);
          capture(page,"admin-tags"); }
        { AuditLan service; service.value.enabled=true; service.value.statusMessage=QStringLiteral("正在发现局域网音乐服务器");
          LanLibraryPage page(&service); capture(page,"lan-discovery");
          QVERIFY(page.findChild<QLineEdit*>("searchEdit")->width() >= 180); }
        { AuditLan service; service.value.enabled=true; service.value.activeServerId="home";
          LanLibraryServer server; server.serverId="home"; server.displayName=QStringLiteral("家里的音乐服务器"); server.addresses={"https://192.0.2.1:9001"};
          server.fingerprint="2fa4108c981ecb77ebd8c92450172580293cbfedfb64288432ea88f5bcde607c"; server.state=LanLibraryServerState::PairingRequired; service.value.servers={server};
          { LanLibraryPage page(&service); capture(page,"lan-pairing"); }
          service.value.servers[0].state=LanLibraryServerState::Online;
          for (const auto& song : sampleCatalog()) {
              LanLibraryTrack track;
              track.media=song; track.available=true; track.favorite=song.mediaId=="1";
              service.value.tracks.append(track);
          }
          service.value.servers[0].trackCount=service.value.tracks.size();
          service.value.servers.append({"study","书房音乐站",{},LanLibraryServerState::Discovered});
          service.value.servers.append({"away","旅行笔记本",{},LanLibraryServerState::Offline});
          LanLibraryPage page(&service);
          page.setMvAssets({"2"});
          QCOMPARE(page.findChild<QTableView*>("trackTable")->model()->rowCount(),service.value.tracks.size());
          capture(page,"lan-online");
          page.setRegistrationAvailable(true);
          capture(page,"lan-registration");
        }
        { MvLibraryBridge catalog(&library,directory.path()); MvVideo record; record.title=QStringLiteral("夜空下的旋律"); record.webUrl=QUrl("https://media.test/mv.mp4"); QVERIFY(catalog.saveBinding(record));
          MvPlayerPage page; page.setLibrary(&catalog); page.setActive(true); capture(page,"mv-player");
          auto* tabs=page.findChild<QTabWidget*>("mvPlayerTabs"); QVERIFY(tabs); tabs->setCurrentIndex(1); capture(page,"mv-library");
          page.findChild<QPushButton*>("mvCatalogAdd")->click();
          auto* binding=page.findChild<QDialog*>("mvBindingDialog"); QVERIFY(binding); capture(*binding,"mv-binding"); binding->reject();
          page.setActive(false); }
        LibraryPlaylistBridge playlists(&library); QVERIFY(playlists.createPlaylist(QStringLiteral("夜间音乐"),QStringLiteral("精选歌曲"),{}));
        AuditHost host; MusicCommandRuntime commands([] { return QJsonObject{{"state","paused"}}; });
        host.capabilities.insert(PluginCapabilities::MusicCommands,&commands); host.capabilities.insert(PluginCapabilities::PlaylistLibrary,&playlists);
        AuditPlaybackRate speed;
        host.capabilities.insert(PluginCapabilities::PlaybackRate, &speed);
        AuditPhone phone;
        host.capabilities.insert(PluginCapabilities::PhonePlayback,&phone);
        for (const QString& stem : {QString("PhoneLink"),QString("ThemeSwitcher"),QString("Playlist"),QString("MusicAssistant"),QString("DesktopPet"),QString("Visualizer"),QString("PlaybackSpeed")}) {
            LoadedAuditPlugin loaded(QString::fromUtf8(QTMUSIC_UI_PLUGIN_DIR)+"/"+QString::fromUtf8(QTMUSIC_UI_PLUGIN_PREFIX)+"QtMusic"+stem+"Plugin"+QString::fromUtf8(QTMUSIC_UI_PLUGIN_SUFFIX));
            auto* instance=loaded.loader.instance(); QVERIFY2(instance,qPrintable(loaded.loader.errorString()));
            loaded.plugin=qobject_cast<IBasePlugin*>(instance); QVERIFY(loaded.plugin);
            loaded.plugin->setCore(&host);
            if (stem == "PlaybackSpeed") QVERIFY(loaded.plugin->initialize());
            QVERIFY2(loaded.plugin->startPlugin(),qPrintable(stem));
            auto* view=qobject_cast<IPluginWidget*>(instance); QVERIFY(view && view->widget()); capture(*view->widget(),stem.toLower());
            if (stem == "PlaybackSpeed" || stem == "MusicAssistant" || stem == "Playlist" || stem == "PhoneLink") {
                view->widget()->show();
                QCoreApplication::processEvents();
            }
            if (stem == "PhoneLink") {
                auto* art = view->widget()->findChild<QWidget*>("phoneLinkArt");
                auto* note = view->widget()->findChild<QVariantAnimation*>("phoneNoteFlight");
                auto* toggle = view->widget()->findChild<QPushButton*>("phoneLinkToggle");
                QVERIFY(art && note && toggle);
                const auto original = art->grab().toImage();
                QSignalSpy clicked(toggle, &QPushButton::clicked);
                QEnterEvent enter({42, 30}, {42, 30}, {42, 30});
                QApplication::sendEvent(art, &enter);
                QCOMPARE(note->state(), QAbstractAnimation::Running);
                note->setCurrentTime(335);
                QVERIFY(art->grab().toImage() != original);
                note->setCurrentTime(3 * note->duration() + 645);
                QCOMPARE(note->state(), QAbstractAnimation::Running);
                QVERIFY(art->grab().toImage() != original);
                QEvent leave(QEvent::Leave);
                QApplication::sendEvent(art, &leave);
                QCOMPARE(note->state(), QAbstractAnimation::Stopped);
                QCOMPARE(art->grab().toImage(), original);
                QCOMPARE(clicked.count(), 0);
            }
            if (stem == "PlaybackSpeed") {
                auto* group = view->widget()->findChild<QButtonGroup*>();
                QVERIFY(group && group->buttons().size() == 7);
                group->button(4)->click();
                QCOMPARE(speed.playbackRate(), 1.5);
                QCOMPARE(view->widget()->findChild<QLabel*>("musicSpeedValue")->text(), QStringLiteral("1.5×"));
                auto* ruler = view->widget()->findChild<QWidget*>("musicSpeedRuler");
                QVERIFY(ruler);
                auto* travel = ruler->findChild<QVariantAnimation*>("speedNeedleTravel");
                QVERIFY(travel && travel->state() == QAbstractAnimation::Running);
                travel->setCurrentTime(70);
                const auto position = travel->currentValue().toReal();
                QVERIFY(position > 2.0 && position < 4.0);
                QTest::mouseClick(ruler, Qt::LeftButton, {}, QPoint(ruler->width()/2, ruler->height()/2));
                QCOMPARE(speed.playbackRate(), 1.25);
                QVERIFY(group->button(3)->isChecked());
                QCOMPARE(travel->startValue().toReal(), position);
                travel->setCurrentTime(travel->duration());
                QCOMPARE(travel->currentValue().toReal(), 3.0);
                qApp->setProperty("qtMusicReducedMotion", true);
                group->button(2)->click();
                qApp->setProperty("qtMusicReducedMotion", false);
                QCOMPARE(travel->state(), QAbstractAnimation::Stopped);
                QCOMPARE(speed.playbackRate(), 1.0);
            }
            if (stem=="Playlist") {
                auto* card=view->widget()->findChild<QWidget*>("playlistCard"); QVERIFY(card);
                auto* open=card->findChild<QPushButton*>(); QVERIFY(open);
                const auto original = open->grab().toImage();
                const auto geometry = open->geometry();
                QEnterEvent enter({60, 40}, {60, 40}, {60, 40});
                QApplication::sendEvent(open, &enter);
                auto* sleeve = open->findChild<QVariantAnimation*>("playlistSleeve");
                QVERIFY(sleeve && sleeve->state() == QAbstractAnimation::Running);
                sleeve->setCurrentTime(330);
                const auto revealed = open->grab().toImage();
                QVERIFY(original != revealed);
                sleeve->setCurrentTime(560);
                QVERIFY(revealed != open->grab().toImage());
                QCOMPARE(sleeve->loopCount(), -1);
                sleeve->setCurrentTime(sleeve->duration() * 3);
                QCOMPARE(sleeve->state(), QAbstractAnimation::Running);
                QVERIFY(open->grab().toImage() != original);
                sleeve->setCurrentTime(sleeve->duration() * 3 + 330);
                QCOMPARE(open->grab().toImage(), revealed);
                sleeve->setCurrentTime(sleeve->duration() * 3 + 625);
                QVERIFY(open->grab().toImage() != revealed);
                QCOMPARE(open->geometry(), geometry);
                QEvent leave(QEvent::Leave);
                QApplication::sendEvent(open, &leave);
                QCOMPARE(sleeve->loopCount(), 1);
                sleeve->setCurrentTime(sleeve->duration());
                QCOMPARE(sleeve->state(), QAbstractAnimation::Stopped);
                QCOMPARE(open->grab().toImage(), original);
                QApplication::sendEvent(open, &enter);
                sleeve->setCurrentTime(120);
                open->click();
                QCOMPARE(sleeve->state(), QAbstractAnimation::Stopped);
                capture(*view->widget(),"playlist-detail");
            }
            if (stem=="DesktopPet") {
                BtForm entry;
                entry.resize(195, 38);
                const auto icon = view->widgetIcon();
                QVERIFY(!icon.availableSizes(QIcon::Active, QIcon::Off).isEmpty());
                QVERIFY(!icon.availableSizes(QIcon::Active, QIcon::On).isEmpty());
                entry.setIconAndText(icon, view->widgetTitle(), 100);
                entry.show();
                QEnterEvent enter({28, 19}, {28, 19}, {28, 19});
                QApplication::sendEvent(&entry, &enter);
                auto* gesture = entry.findChild<QVariantAnimation*>("homeGesture");
                QVERIFY(gesture);
                entry.setHoverProgress(1);
                const QRect sticker(98, 3, 34, 32);
                const auto blank = entry.grab(sticker).toImage();
                gesture->setCurrentTime(gesture->duration() * 3 + 360);
                const auto smile = entry.grab(sticker).toImage();
                QVERIFY(smile != blank);
                QTest::mouseClick(&entry, Qt::LeftButton, {}, QPoint(27,19));
                auto* tap = entry.findChild<QVariantAnimation*>("homeTap");
                QVERIFY(tap && tap->state() == QAbstractAnimation::Running);
                tap->setCurrentTime(tap->duration() - 1);
                const auto laugh = entry.grab(sticker).toImage();
                tap->setCurrentTime(tap->duration());
                QVERIFY(entry.grab(sticker).toImage() != laugh);
                QCOMPARE(gesture->state(), QAbstractAnimation::Running);
                entry.hide();
                QCOMPARE(gesture->state(), QAbstractAnimation::Stopped);
                auto* tabs=view->widget()->findChild<QTabWidget*>("petSettingsTabs"); QVERIFY(tabs);
                tabs->setCurrentIndex(1); capture(*view->widget(),"desktoppet-actions",true);
                tabs->setCurrentIndex(2); capture(*view->widget(),"desktoppet-dance",true);
            }
            if (stem=="MusicAssistant") {
                auto* input = view->widget()->findChild<QLineEdit*>("musicAssistantQuickInput");
                auto* wave = view->widget()->findChild<QVariantAnimation*>("assistantInputWave");
                QVERIFY(wave && input);
                input->setText(QStringLiteral("播放歌单"));
                QCOMPARE(wave->state(), QAbstractAnimation::Running);
                wave->setCurrentTime(200);
                auto* waveform = qobject_cast<QWidget*>(wave->parent());
                QVERIFY(waveform);
                const auto crest = waveform->grab().toImage();
                input->setText(QStringLiteral("播放歌单 夜间音乐"));
                QCOMPARE(wave->currentTime(), 200);
                wave->setCurrentTime(wave->duration());
                QCOMPARE(wave->state(), QAbstractAnimation::Stopped);
                QVERIFY(waveform->grab().toImage() != crest);
                qApp->setProperty("qtMusicReducedMotion", true);
                input->setText(QStringLiteral("播放"));
                input->clear();
                qApp->setProperty("qtMusicReducedMotion", false);
                QCOMPARE(wave->state(), QAbstractAnimation::Stopped);
                for (const QString& object : {QString("musicAssistantCommandTerminal"),QString("musicAssistantFeedbackTerminal")}) {
                    auto* terminal=view->widget()->findChild<QWidget*>(object); QVERIFY(terminal); capture(*terminal,object);
                }
            }
        }
        if (!m_output.isEmpty()) {
            QFile report(m_output+"/report.json"); QVERIFY(report.open(QIODevice::WriteOnly));
            const auto bytes = QJsonDocument(m_report).toJson();
            QCOMPARE(report.write(bytes),bytes.size());
        }
        QVERIFY2(m_failures.isEmpty(),qPrintable(m_failures.join('\n')));
    }
};
QTEST_MAIN(PluginLayoutAuditTest)
#include "tst_pluginlayoutaudit.moc"
