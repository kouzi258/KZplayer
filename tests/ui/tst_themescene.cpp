#include "plugins/theme_switcher/themeswitcherplugin.h"
#include "themeruntime.h"
#include <QApplication>
#include <QTest>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QSlider>
#include <QDir>
#include <QFontDatabase>
#include <QTemporaryDir>
#include "music_commands/musiccommandruntime.h"
#include "music_assistant/assistantchatruntime.h"
#include <QStandardPaths>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QUuid>
#include <QScopeGuard>
#include <QFileDialog>
#include <QTimer>
#include <QLineEdit>

class SceneHost final : public IBasePlugin, public IThemeManager
{
public:
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return nullptr; }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IConfigManager* configManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return const_cast<SceneHost*>(this); }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
    QString currentTheme() const override { return currentSnapshot().themeId; }
    void setTheme(const QString& id) override { QtMusicTheme::applyTheme(*qApp, QtMusicTheme::themeById(id)); }
    QStringList availableThemes() const override { return QtMusicTheme::availableThemeIds(); }
    ThemeSnapshot currentSnapshot() const override { return ThemeRuntime::instance().current(); }
    QVariant token(const QString& name,const QVariant& fallback = {}) const override { return ThemeRuntime::instance().token(name,fallback); }
    QString loadFile(const QString&) const override { return {}; }
    void registerWidget(const QString&, QWidget* widget) override { ThemeRuntime::instance().registerWidget(widget); }
    bool setBackgroundImage(const QString& path, QString* error = nullptr) override {
        if (!QtMusicTheme::setThemeBackgroundImage(currentTheme(),path,error)) return false;
        setTheme(currentTheme());
        return true;
    }
};

class ThemeSceneTest : public QObject
{
    Q_OBJECT
private slots:
    void speechUsesAvailableThemesAndRespectsDisable()
    {
        SceneHost host;
        ThemeSwitcherPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        const auto previous = host.currentTheme();
        MusicCommandRuntime runtime({});
        runtime.setPluginTools("qt_music.theme_switcher", &plugin);
        AssistantModelConfig config;
        config.keyReader = [] { return QString(); };
        AssistantChatRuntime chat(&runtime, ":memory:", true, {}, nullptr, config);
        QVERIFY(chat.sendMessage("把主题换成暖纸，然后查看当前主题"));
        QTRY_VERIFY_WITH_TIMEOUT(!chat.chatState().value("busy").toBool(), 1200);
        QCOMPARE(host.currentTheme(), QStringLiteral("warm_paper"));
        QVERIFY(chat.history().last().toObject().value("reply").toString().contains("暖纸"));
        QVERIFY(!chat.sendMessage("把主题换成任意不存在的样式"));
        runtime.setPluginTools("qt_music.theme_switcher", nullptr);
        QVERIFY(!chat.sendMessage("换成赛博朋克主题"));
        if (host.availableThemes().contains(previous)) host.setTheme(previous);
    }
    void themePreviewsAreFilledOnlyWhenOpened()
    {
        SceneHost host;
        ThemeSwitcherPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        auto* page = plugin.widget();
        const auto buttons = page->findChildren<QPushButton*>("themeChoiceButton");
        QVERIFY(!buttons.isEmpty());
        QHash<QString,qint64> initial;
        for (auto* b : buttons) {
            QVERIFY(!b->icon().isNull());
            initial.insert(b->property("themeId").toString(), b->icon().cacheKey());
        }
        QVERIFY(plugin.startPlugin());
        auto loaded = [&] {
            int count = 0;
            for (auto* b : page->findChildren<QPushButton*>("themeChoiceButton"))
                if (initial.value(b->property("themeId").toString()) != b->icon().cacheKey()) ++count;
            return count;
        };
        QCoreApplication::processEvents();
        QCOMPARE(loaded(), 0);
        page->show();
        QTRY_COMPARE(loaded(), int(initial.size()));
        page->hide();
        plugin.cleanup();
    }

    void sceneSwitchResizeAndThemeChoices()
    {
        QFontDatabase::addApplicationFont(QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/msyh.ttc")));
        SceneHost host;
        QWidget shell; shell.setObjectName(QStringLiteral("QtMusic")); shell.resize(1280,800);
        shell.setProperty("surfaceRole",QStringLiteral("window"));
        auto* root = new QVBoxLayout(&shell); root->setContentsMargins(0,0,0,0); root->setSpacing(0);
        auto* header = new QFrame; header->setObjectName(QStringLiteral("headerBar")); header->setFixedHeight(72);
        header->setProperty("surfaceRole",QStringLiteral("panel"));
        auto* headerLayout = new QHBoxLayout(header); headerLayout->setContentsMargins(28,0,28,0);
        auto* brand = new QLabel(QStringLiteral("Kzplayer")); brand->setProperty("textRole",QStringLiteral("title"));
        headerLayout->addWidget(brand); headerLayout->addStretch();
        headerLayout->addWidget(new QLabel(QStringLiteral("MUSIC / AFTER DARK")));
        root->addWidget(header);
        auto* middle = new QHBoxLayout; middle->setSpacing(0);
        auto* rail = new QFrame; rail->setObjectName(QStringLiteral("navigationRail")); rail->setFixedWidth(220);
        rail->setProperty("surfaceRole",QStringLiteral("panel"));
        auto* nav = new QVBoxLayout(rail); nav->setContentsMargins(22,28,22,20); nav->setSpacing(22);
        for (const QString& label : {QStringLiteral("在线音乐"),QStringLiteral("局域网音乐"),QStringLiteral("我的音乐"),
             QStringLiteral("我喜欢"),QStringLiteral("本地下载"),QStringLiteral("最近播放"),
             QStringLiteral("歌单"),QStringLiteral("音乐可视化"),QStringLiteral("主题中心")}) nav->addWidget(new QLabel(label));
        nav->addStretch(); nav->addWidget(new QPushButton(QStringLiteral("＋  导入音乐")));
        middle->addWidget(rail);
        auto* content = new QFrame; content->setObjectName(QStringLiteral("contentFrame"));
        content->setProperty("surfaceRole",QStringLiteral("window"));
        auto* contentLayout = new QVBoxLayout(content); contentLayout->setContentsMargins(0,0,0,0);
        host.setTheme(QStringLiteral("cyberpunk"));
        ThemeSwitcherPlugin plugin; plugin.setCore(&host); QVERIFY(plugin.startPlugin());
        contentLayout->addWidget(plugin.widget()); middle->addWidget(content,1); root->addLayout(middle,1);
        auto* bar = new QFrame; bar->setObjectName(QStringLiteral("playbackBar")); bar->setFixedHeight(98);
        bar->setProperty("surfaceRole",QStringLiteral("elevated"));
        auto* barLayout = new QVBoxLayout(bar); barLayout->setContentsMargins(22,12,22,16);
        auto* progress = new QSlider(Qt::Horizontal); progress->setValue(36); barLayout->addWidget(progress);
        auto* transport = new QHBoxLayout;
        transport->addWidget(new QLabel(QStringLiteral("夜城电台\n选择一首音乐，开启今夜旅程"))); transport->addStretch();
        transport->addWidget(new QPushButton(QStringLiteral("上一首"))); transport->addWidget(new QPushButton(QStringLiteral("播放")));
        transport->addWidget(new QPushButton(QStringLiteral("下一首"))); transport->addStretch();
        transport->addWidget(new QLabel(QStringLiteral("00:00  /  00:00"))); barLayout->addLayout(transport); root->addWidget(bar);
        shell.show(); host.setTheme(QStringLiteral("cyberpunk"));
        QVERIFY(!QtMusicTheme::themeById(QStringLiteral("cyberpunk")).sceneImage.isEmpty());
        QCoreApplication::processEvents();
        auto* backdrop = shell.findChild<QWidget*>(QStringLiteral("themeSceneBackdrop"));
        QVERIFY(backdrop && backdrop->isVisible());
        QVERIFY(backdrop->testAttribute(Qt::WA_TransparentForMouseEvents));
        QCOMPARE(backdrop->geometry(),shell.rect());
        const QImage scene = shell.grab().toImage();
        backdrop->hide(); const QImage plain = shell.grab().toImage();
        QVERIFY(scene != plain); backdrop->show();
        // These production surface roles must not paint opaque palette fills
        // beneath their translucent QSS backgrounds.
        for (const QPoint point : {QPoint(130,500),QPoint(900,40),QPoint(900,775)})
            QVERIFY(scene.pixel(point) != plain.pixel(point));
        const QString preview = qEnvironmentVariable("QTMUSIC_THEME_SCENE_PREVIEW_DIR");
        if (!preview.isEmpty()) {
            QVERIFY(QDir().mkpath(preview));
            QVERIFY(scene.save(QDir(preview).filePath(QStringLiteral("cyberpunk-shell.png"))));
        }
        for (const QSize size : {QSize(1100,700),QSize(1600,1000)}) {
            shell.resize(size); QCoreApplication::processEvents();
            QCOMPARE(backdrop->geometry(),shell.rect());
            const auto buttons = plugin.widget()->findChildren<QPushButton*>(QStringLiteral("themeChoiceButton"));
            QCOMPARE(buttons.size(),host.availableThemes().size());
            for (auto* a: buttons) for (auto* b: buttons) if (a != b) QVERIFY(!a->geometry().intersects(b->geometry()));
        }
        auto* choices = plugin.widget()->findChild<QScrollArea*>();
        QVERIFY(choices);
        for (auto* button : plugin.widget()->findChildren<QPushButton*>()) {
            if (button->property("themeId").toString() == QStringLiteral("stage_dark")) {
                choices->ensureWidgetVisible(button); QTest::mouseClick(button,Qt::LeftButton);
            }
        }
        QCOMPARE(host.currentTheme(),QStringLiteral("stage_dark"));
        QVERIFY(!backdrop->isVisible());
        QVERIFY(plugin.widget()->autoFillBackground());
        host.setTheme(QStringLiteral("cyberpunk"));
        QVERIFY(backdrop->isVisible());
        QCOMPARE(shell.findChildren<QWidget*>(QStringLiteral("themeSceneBackdrop")).size(),1);
        plugin.cleanup();
    }
    void backgroundJsonPersistsAndInvalidImagesKeepPreviousChoice()
    {
        const QString oldName = QCoreApplication::applicationName();
        const bool oldTestMode = QStandardPaths::isTestModeEnabled();
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setApplicationName(QStringLiteral("QtMusicBackgroundTest-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        const QDir themes(QtMusicTheme::themeOverrideDirectory());
        const QDir scenes(themes.filePath(QStringLiteral("../scenes")));
        const auto cleanup = qScopeGuard([&] {
            // Only files in this test's fresh UUID namespace are removed.
            for (const auto& file : scenes.entryInfoList(QDir::Files)) QFile::remove(file.absoluteFilePath());
            QFile::remove(themes.filePath(QStringLiteral("cyberpunk.json")));
            QDir().rmdir(scenes.absolutePath()); QDir().rmdir(themes.absolutePath());
            QDir parent = themes; parent.cdUp(); QDir().rmdir(parent.absolutePath());
            parent.cdUp(); QDir().rmdir(parent.absolutePath());
            QCoreApplication::setApplicationName(oldName); QStandardPaths::setTestModeEnabled(oldTestMode);
        });
        QTemporaryDir input;
        const QString selected = input.filePath(QStringLiteral("雨夜 背景.png"));
        QImage image(80,60,QImage::Format_RGB32); image.fill(QColor("#143b61")); QVERIFY(image.save(selected));
        SceneHost host; host.setTheme(QStringLiteral("cyberpunk"));
        const auto originalColors = QtMusicTheme::themeById(QStringLiteral("cyberpunk")).accentColor;
        QString error;
        ThemeSwitcherPlugin plugin; plugin.setCore(&host); QVERIFY(plugin.startPlugin()); plugin.widget()->show();
        auto* background = plugin.widget()->findChild<QPushButton*>(QStringLiteral("themeBackgroundButton"));
        QVERIFY(background && background->isEnabled());
        const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs,true);
        const auto restoreDialogMode = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs,nativeDisabled); });
        bool timedOut = false;
        QTimer watchdog; watchdog.setSingleShot(true); watchdog.setInterval(5000);
        connect(&watchdog,&QTimer::timeout,[&] {
            timedOut = true;
            for (QWidget* window : QApplication::topLevelWidgets())
                if (auto* dialog = qobject_cast<QDialog*>(window)) {
                    qWarning() << "Dialog timeout" << dialog->metaObject()->className() << dialog->windowTitle();
                    if (auto* picker = qobject_cast<QFileDialog*>(dialog)) qWarning() << picker->selectedFiles();
                    for (auto* label : dialog->findChildren<QLabel*>()) qWarning() << label->text();
                    dialog->reject();
                }
        });
        bool dialogSeen = false;
        QTimer::singleShot(50,[&] {
            for (QWidget* window : QApplication::topLevelWidgets()) if (auto* dialog = qobject_cast<QFileDialog*>(window)) {
                dialogSeen = true; dialog->reject();
            }
        });
        watchdog.start(); QTest::mouseClick(background,Qt::LeftButton); watchdog.stop();
        QVERIFY(!timedOut);
        QVERIFY(dialogSeen);
        QVERIFY(!QFile::exists(themes.filePath(QStringLiteral("cyberpunk.json"))));
        QTimer::singleShot(50,[&] {
            for (QWidget* window : QApplication::topLevelWidgets()) if (auto* dialog = qobject_cast<QFileDialog*>(window)) {
                dialog->setDirectory(QFileInfo(selected).absolutePath());
                dialog->selectFile(QFileInfo(selected).fileName());
                QTimer::singleShot(150,dialog,[dialog,selected] {
                    if (auto* name = dialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))) name->setText(selected);
                    QMetaObject::invokeMethod(dialog,"accept",Qt::DirectConnection);
                });
            }
        });
        watchdog.start(); QTest::mouseClick(background,Qt::LeftButton); watchdog.stop();
        QVERIFY(!timedOut);
        QFile json(themes.filePath(QStringLiteral("cyberpunk.json")));
        QVERIFY(json.open(QFile::ReadOnly)); const QByteArray saved = json.readAll(); json.close();
        auto root = QJsonDocument::fromJson(saved).object();
        QVERIFY(root.value(QStringLiteral("scene")).toObject().value(QStringLiteral("image")).toString().startsWith(QStringLiteral("../scenes/")));
        const auto configured = QtMusicTheme::themeById(QStringLiteral("cyberpunk"));
        QCOMPARE(configured.accentColor,originalColors);
        QCOMPARE(ThemeRuntime::instance().token(QStringLiteral("scene.image")).toString(),configured.sceneImage);
        QVERIFY(configured.sceneImage != selected);
        QVERIFY(QFile::remove(selected));
        QCOMPARE(QImage(QtMusicTheme::themeById(QStringLiteral("cyberpunk")).sceneImage),image);
        QVERIFY(QtMusicTheme::themeById(QStringLiteral("warm_paper")).sceneImage.isEmpty());
        QFile bad(input.filePath(QStringLiteral("broken.png"))); QVERIFY(bad.open(QFile::WriteOnly)); bad.write("not an image"); bad.close();
        QVERIFY(!host.setBackgroundImage(bad.fileName(),&error)); QVERIFY(!error.isEmpty());
        QVERIFY(json.open(QFile::ReadOnly)); QCOMPARE(json.readAll(),saved); json.close();
        root.insert(QStringLiteral("customMetadata"),QStringLiteral("keep me"));
        QVERIFY(json.open(QFile::WriteOnly|QFile::Truncate)); json.write(QJsonDocument(root).toJson()); json.close();
        image.fill(QColor("#805080")); QVERIFY(image.save(selected));
        QVERIFY2(host.setBackgroundImage(selected,&error),qPrintable(error));
        QVERIFY(json.open(QFile::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(json.readAll()).object().value(QStringLiteral("customMetadata")).toString(),QStringLiteral("keep me"));
        json.close();
        QVERIFY(QtMusicTheme::themeById(QStringLiteral("cyberpunk")).sceneImage != configured.sceneImage);
        QCOMPARE(QImage(QtMusicTheme::themeById(QStringLiteral("cyberpunk")).sceneImage),image);
    }
};
QTEST_MAIN(ThemeSceneTest)
#include "tst_themescene.moc"
