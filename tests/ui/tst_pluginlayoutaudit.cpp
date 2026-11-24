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
#include "interface/PluginCapabilities.h"
#include "plugincore.h"
#include "tests/assistant_voice/testvoicebus.h"
#include "themeruntime.h"
#include "qtmusicshell.h"
#include "listitembox.h"
#include "widgets/pagetransitioncontroller.h"
#include <QApplication>
#include <QDir>
#include <QDialog>
#include <QFile>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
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
    explicit LoadedAuditPlugin(const QString& file) : loader(file) { loader.setLoadHints(QLibrary::ResolveAllSymbolsHint); }
    ~LoadedAuditPlugin() { if (plugin) { plugin->cleanup(); plugin->setCore(nullptr); } loader.unload(); }
};

class PluginLayoutAuditTest final : public QObject {
    Q_OBJECT
    QJsonArray m_report;
    QString m_output;
    QStringList m_failures;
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
                    auto* table=page.findChild<QTableWidget*>("onlineMusicTable"); QVERIFY(table);
                    QVERIFY(table->columnWidth(0)>=140);
                }
                if (id=="lan-online") {
                    auto* table=page.findChild<QTableWidget*>("trackTable"); QVERIFY(table);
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
                const QString image=m_output+"/"+name+".png";
                QVERIFY2(page.grab().save(image),qPrintable(image));
                m_report.append(QJsonObject{{"surface",id},{"theme",theme},{"width",size.width()},{"height",size.height()},
                    {"actualWidth",page.width()},{"actualHeight",page.height()},{"issues",issues},{"image",image}});
                page.hide();
            }
        }
    }
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("QtMusicUiAudit");
        m_output=qEnvironmentVariable("QTMUSIC_PLUGIN_UI_REVIEW_DIR",QCoreApplication::applicationDirPath()+"/plugin-ui-audit");
        QVERIFY(QDir().mkpath(m_output));
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/msyh.ttc"));
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/georgia.ttf"));
    }
    void productionShellAndCompactLibrary() {
        QWidget window; QtMusicShell shell; shell.setupUi(&window);
        shell.local->setIconAndText(":/images/local.png",QStringLiteral("本地音乐"),4);
        shell.like->setIconAndText(":/images/like_2.png",QStringLiteral("我喜欢"),3);
        shell.recent->setIconAndText(":/images/recent.png",QStringLiteral("最近播放"),5);
        shell.rec->setIconAndText(":/images/rec.png",QStringLiteral("发现音乐"),0);
        shell.music->setIconAndText(":/images/music.png",QStringLiteral("音乐馆"),2);
        shell.radio->setIconAndText(":/images/radio.png",QStringLiteral("电台"),1);
        shell.local->setActive(true);
        shell.localPage->setCommonPageUI(QStringLiteral("本地音乐"),":/images/localbg.png");
        MusicList tracks;
        const QStringList titles={QStringLiteral("在安静的午后，听一首喜欢的歌"),QStringLiteral("夜空下的旋律"),QStringLiteral("那些缓慢流动的时光"),QStringLiteral("A little room for music")};
        for (int i=0;i<12;++i) {
            Music music; music.setMusicId(QString::number(i)); music.setMusicUrl(QUrl::fromLocalFile("D:/music/track.flac"));
            music.setMusicName(titles[i%titles.size()]); music.setMusicSinger(QStringLiteral("独立音乐人 / 合作歌手"));
            music.setMusicAlbum(QStringLiteral("给日常留一点空白 · 精选专辑")); tracks.append(music);
        }
        shell.localPage->reFresh(tracks); shell.stackedWidget->setCurrentWidget(shell.localPage);
        shell.musicName->setText(titles.first()); shell.musicSinger->setText(QStringLiteral("独立音乐人 · 给日常留一点空白"));
        const QStringList plugins={QStringLiteral("局域网音乐"),QStringLiteral("上传音乐"),QStringLiteral("歌单"),QStringLiteral("在线 MV"),QStringLiteral("音乐可视化"),QStringLiteral("音乐助手"),QStringLiteral("桌面宠物"),QStringLiteral("主题中心")};
        BtForm* last=nullptr;
        for (const QString& name:plugins) {
            auto* entry=new BtForm(shell.myMusicPluginHost); entry->setIconAndText(":/images/music.png",name,10);
            shell.myMusicPluginLayout->addWidget(entry); last=entry;
        }
        auto* scroll=window.findChild<QScrollArea*>("navigationScroll"); QVERIFY(scroll);
        for (const QString& theme:{QString("studio_light"),QString("stage_dark"),QString("warm_paper")}) {
            ThemeRuntime::instance().apply(*qApp,QtMusicTheme::themeById(theme));
            for (const QSize size:{QSize(1100,700),QSize(1280,800),QSize(1600,1000)}) {
                window.resize(size); window.show(); QTest::qWait(30);
                QCOMPARE(window.size(),size);
                QVERIFY(shell.lineEdit->width()>=200);
                scroll->ensureWidgetVisible(last); QCoreApplication::processEvents();
                QVERIFY(scroll->viewport()->rect().contains(last->mapTo(scroll->viewport(),last->rect().center())));
                scroll->verticalScrollBar()->setValue(0);
                for (auto* row:shell.localPage->findChildren<ListItemBox*>()) {
                    auto* actions=row->findChild<QWidget*>("trackRowActions"); QVERIFY(actions);
                    auto* list=shell.localPage->findChild<QListWidget*>("libraryMusicList"); QVERIFY(list);
                    QVERIFY2(row->width()<=list->viewport()->width(),qPrintable(QString("%1 %2: row %3 viewport %4").arg(theme).arg(size.width()).arg(row->width()).arg(list->viewport()->width())));
                    QVERIFY(row->rect().contains(actions->geometry()));
                    auto* title=row->findChild<QLabel*>("trackRowTitle"); QVERIFY(title && title->width()>=70);
                }
                const QString name=QString("shell-%1-%2x%3").arg(theme).arg(size.width()).arg(size.height());
                QVERIFY(window.grab().save(m_output+"/"+name+".png"));
                m_report.append(QJsonObject{{"surface","shell"},{"theme",theme},{"width",size.width()},{"height",size.height()},{"issues",QJsonArray{}},{"image",m_output+"/"+name+".png"}});
            }
        }
        ThemeRuntime::instance().apply(*qApp,QtMusicTheme::themeById("studio_light"));
        window.resize(1280,800);
        shell.likePage->setCommonPageUI(QStringLiteral("我喜欢"),":/images/ilikebg.png");
        shell.likePage->reFresh(tracks);
        shell.local->setActive(false);
        shell.like->setActive(true);
        shell.stackedWidget->setCurrentWidget(shell.likePage);
        auto* motion=shell.stackedWidget->findChild<PageTransitionController*>("pageTransitions",Qt::FindDirectChildrenOnly);
        QVERIFY(motion && motion->isRunning());
        QTest::qWait(20);
        const QImage entering=window.grab().toImage();
        QVERIFY(entering.save(m_output+"/transition-entering.png"));
        QTest::qWait(45);
        QVERIFY(window.grab().save(m_output+"/transition-middle.png"));
        QTRY_VERIFY_WITH_TIMEOUT(!motion->isRunning(),1000);
        const QImage settled=window.grab().toImage();
        QVERIFY(settled.save(m_output+"/transition-complete.png"));
        QVERIFY(entering != settled);
        // Export real frames for a replayable visual review (no synthesized
        // interpolation). The browser gallery can loop this navigation.
        shell.stackedWidget->setCurrentWidget(shell.recPage);
        for (int frame = 0; frame < 20; ++frame) {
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
        CommonPage compact; compact.setCommonPageUI(QStringLiteral("本地音乐"),":/images/localbg.png");
        compact.reFresh(tracks); capture(compact,"library");
        MusicList empty; compact.reFresh(empty); capture(compact,"library-empty");
        QVERIFY(compact.findChild<QLabel*>("libraryEmptyState")->isVisibleTo(&compact));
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
          auto* panel=new AccountPanel; panel->setServerId(account.serverId); panel->render({},{}); page.setAccountPanel(panel);
          HostMediaTrack track; track.mediaId="song"; track.title=QStringLiteral("夜空下的旋律：这是一首名称较长的测试歌曲"); track.artist=QStringLiteral("音乐人 / 合作歌手"); track.album=QStringLiteral("夜间精选专辑");
          page.setTracks({track,track,track}); capture(page,"online-tracks"); }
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
          server.fingerprint=QString(64,'a'); server.state=LanLibraryServerState::PairingRequired; service.value.servers={server};
          { LanLibraryPage page(&service); capture(page,"lan-pairing"); }
          service.value.servers[0].state=LanLibraryServerState::Online;
          LanLibraryTrack track; track.media.mediaId="song"; track.media.requestContextId="home"; track.media.title=QStringLiteral("夜空下的旋律"); track.media.artist=QStringLiteral("音乐人"); track.media.album=QStringLiteral("精选专辑"); track.available=true;
          service.value.tracks={track};
          service.value.servers[0].trackCount=1;
          { LanLibraryPage page(&service); QCOMPARE(page.findChild<QTableWidget*>("trackTable")->rowCount(),1); capture(page,"lan-online"); }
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
        for (const QString& stem : {QString("ThemeSwitcher"),QString("Playlist"),QString("MusicAssistant"),QString("DesktopPet"),QString("Visualizer")}) {
            LoadedAuditPlugin loaded(QString::fromUtf8(QTMUSIC_UI_PLUGIN_DIR)+"/"+QString::fromUtf8(QTMUSIC_UI_PLUGIN_PREFIX)+"QtMusic"+stem+"Plugin"+QString::fromUtf8(QTMUSIC_UI_PLUGIN_SUFFIX));
            auto* instance=loaded.loader.instance(); QVERIFY2(instance,qPrintable(loaded.loader.errorString()));
            loaded.plugin=qobject_cast<IBasePlugin*>(instance); QVERIFY(loaded.plugin);
            loaded.plugin->setCore(&host); QVERIFY2(loaded.plugin->startPlugin(),qPrintable(stem));
            auto* view=qobject_cast<IPluginWidget*>(instance); QVERIFY(view && view->widget()); capture(*view->widget(),stem.toLower());
            if (stem=="Playlist") {
                auto* card=view->widget()->findChild<QWidget*>("playlistCard"); QVERIFY(card);
                auto* open=card->findChild<QPushButton*>(); QVERIFY(open); open->click();
                capture(*view->widget(),"playlist-detail");
            }
            if (stem=="DesktopPet") {
                auto* tabs=view->widget()->findChild<QTabWidget*>("petSettingsTabs"); QVERIFY(tabs);
                tabs->setCurrentIndex(1); capture(*view->widget(),"desktoppet-actions",true);
                tabs->setCurrentIndex(2); capture(*view->widget(),"desktoppet-dance",true);
            }
            if (stem=="MusicAssistant") {
                for (const QString& object : {QString("musicAssistantCommandTerminal"),QString("musicAssistantFeedbackTerminal")}) {
                    auto* terminal=view->widget()->findChild<QWidget*>(object); QVERIFY(terminal); capture(*terminal,object);
                }
            }
        }
        QFile report(m_output+"/report.json"); QVERIFY(report.open(QIODevice::WriteOnly));
        report.write(QJsonDocument(m_report).toJson()); report.close();
        QVERIFY2(m_failures.isEmpty(),qPrintable(m_failures.join('\n')));
    }
};
QTEST_MAIN(PluginLayoutAuditTest)
#include "tst_pluginlayoutaudit.moc"
