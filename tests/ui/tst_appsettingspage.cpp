#include "widgets/appsettingspage.h"
#include "widgets/playbackpreferenceswidget.h"
#include "widgets/pagenavigationhistory.h"
#include "interface/IThemeManager.h"
#include "themeruntime.h"
#include "themehelper.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTest>

namespace {
template<class T> T* control(QWidget& page, const char* name)
{
    return page.findChild<T*>(QLatin1String(name));
}

struct PlaybackFixture
{
    PlaybackPreferences saved;
    PlaybackPreferences attempted;
    bool writable = true;
    bool saveSucceeds = true;
    int saves = 0;

    AppSettingsBindings bindings()
    {
        AppSettingsBindings result;
        result.playbackPreferences = [this] { return saved; };
        result.playbackWritable = [this] { return writable; };
        result.savePlayback = [this](const PlaybackPreferences& value, QString* error) {
            ++saves;
            attempted = value;
            if (!saveSucceeds) {
                if (error) *error = QStringLiteral("测试存储不可写");
                return false;
            }
            saved = value;
            return true;
        };
        return result;
    }
};

class FakeServers final : public ILanLibraryService
{
public:
    LanLibrarySnapshot value;
    bool accepting = true;
    bool saveQuality = true;
    int discoveries = 0;
    QStringList addresses, connections, synchronizations, qualityRequests;
    QPointer<QObject> observerOwner;
    std::function<void(const LanLibrarySnapshot&)> observer;

    FakeServers() { value.enabled = true; }
    LanLibrarySnapshot lanLibrarySnapshot() const override { return value; }
    bool acceptingRequests() const override { return accepting; }
    void startDiscovery() override { ++discoveries; }
    void addManualAddress(const QString& address) override { addresses.append(address); }
    void setActiveServer(const QString& id) override { value.activeServerId = id; publish(); }
    void connectToServer(const QString& id) override { connections.append(id); }
    void pair(const QString&, const QString&, bool) override {}
    void forget(const QString&) override {}
    void synchronize(const QString& id) override { synchronizations.append(id); }
    void setPreferredQualityProfile(const QString& profile) override
    {
        qualityRequests.append(profile);
        if (saveQuality) value.preferredQualityProfile = profile;
        publish();
    }
    QMetaObject::Connection observeLanLibrary(
        QObject* owner, std::function<void(const LanLibrarySnapshot&)> callback) override
    {
        observerOwner = owner;
        observer = std::move(callback);
        return {};
    }
    void publish() { if (observerOwner && observer) observer(value); }
};

class FakeAudio final : public IAudioOutputService
{
public:
    AudioOutputSnapshot value;
    int refreshes = 0;
    QList<AudioOutputKey> selections;
    QPointer<QObject> observerOwner;
    std::function<void(const AudioOutputSnapshot&)> observer;
    AudioOutputSnapshot audioOutputSnapshot() const override { return value; }
    void refreshAudioOutputs() override { ++refreshes; }
    void selectAudioOutput(const AudioOutputKey& key) override { selections.append(key); }
    void setAutomaticFallback(bool enabled) override { value.autoFallback = enabled; }
    QMetaObject::Connection observeAudioOutput(
        QObject* owner, std::function<void(const AudioOutputSnapshot&)> callback) override
    {
        observerOwner = owner;
        observer = std::move(callback);
        return {};
    }
    void publish() { if (observerOwner && observer) observer(value); }
};

class FakeThemes final : public IThemeManager
{
public:
    QString selected = QStringLiteral("studio_light");
    QString currentTheme() const override { return selected; }
    void setTheme(const QString& value) override { selected = value; }
    QStringList availableThemes() const override { return {"studio_light", "stage_dark"}; }
    ThemeSnapshot currentSnapshot() const override { return {}; }
    QVariant token(const QString&, const QVariant& fallback) const override { return fallback; }
    QString loadFile(const QString&) const override { return {}; }
    void registerWidget(const QString&, QWidget*) override {}
};

LanLibraryServer onlineServer()
{
    LanLibraryServer value;
    value.serverId = QStringLiteral("server-test");
    value.displayName = QStringLiteral("我的音乐服务器");
    value.state = LanLibraryServerState::Online;
    value.trackCount = 128;
    value.statusMessage = QStringLiteral("已连接，曲库同步完成");
    return value;
}
}

class AppSettingsPageTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("QtMusicSettingsTest"));
        QCoreApplication::setApplicationName(QStringLiteral("QtMusicSettingsTest"));
#ifdef Q_OS_WIN
        const int font = QFontDatabase::addApplicationFont(
            QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/msyh.ttc")));
        QVERIFY(font >= 0);
        QApplication::setFont(QFont(QFontDatabase::applicationFontFamilies(font).first(), 10));
#endif
        ThemeRuntime::instance().apply(*qApp, QtMusicTheme::themeById("studio_light"));
        QVERIFY(QFontMetrics(qApp->font()).inFont(QChar(u'设')));
    }

    void motionSettingIsImmediateAndIndependentOfPlayback()
    {
        const auto previous = qApp->property("qtMusicReducedMotion");
        const auto restore = qScopeGuard([previous] { qApp->setProperty("qtMusicReducedMotion", previous); });
        qApp->setProperty("qtMusicReducedMotion", false);
        QList<bool> writes;
        AppSettingsBindings bindings;
        bindings.saveReducedMotion = [&writes](bool value) { writes.append(value); return value; };
        AppSettingsPage page(bindings);
        page.selectSection("appearance");
        page.show();
        auto* reduce = control<QCheckBox>(page, "settingsReducedMotion");
        auto* notice = control<QLabel>(page, "settingsNotice");
        QVERIFY(reduce && notice && !reduce->isChecked());
        reduce->click();
        QVERIFY(qApp->property("qtMusicReducedMotion").toBool());
        page.refresh();
        QVERIFY(reduce->isChecked());
        QCOMPARE(writes, QList<bool>{true});
        reduce->click();
        QVERIFY(!qApp->property("qtMusicReducedMotion").toBool());
        QVERIFY(notice->text().contains(QStringLiteral("未能保存")));
        QCOMPARE(writes, QList<bool>({true, false}));
    }

    void playbackSaveConfirmsOnlySuccessfulPersistence()
    {
        PlaybackFixture fixture;
        AppSettingsPage page(fixture.bindings());
        auto* remember = control<QCheckBox>(page, "rememberPlaybackVolume");
        auto* volume = control<QSpinBox>(page, "startupPlaybackVolume");
        auto* save = control<QPushButton>(page, "settingsSavePlayback");
        auto* status = control<QLabel>(page, "settingsSaveStatus");
        QVERIFY(remember && volume && save && status);
        QVERIFY(!save->isEnabled());
        QVERIFY(!volume->isEnabled());
        remember->click();
        QVERIFY(volume->isEnabled());
        volume->setValue(31);
        QVERIFY(save->isEnabled());
        save->click();
        QCOMPARE(fixture.saves, 1);
        QVERIFY(!fixture.saved.rememberVolume);
        QCOMPARE(fixture.saved.startupVolume, 31);
        QVERIFY(!save->isEnabled());
        QVERIFY(status->text().contains(QStringLiteral("已保存")));

        fixture.saveSucceeds = false;
        volume->setValue(42);
        save->click();
        QCOMPARE(fixture.saves, 2);
        QCOMPARE(fixture.attempted.startupVolume, 42);
        QCOMPARE(fixture.saved.startupVolume, 31);
        QVERIFY(save->isEnabled());
        QVERIFY(status->text().contains(QStringLiteral("保存失败")));
        QVERIFY(status->text().contains(QStringLiteral("测试存储不可写")));
        QVERIFY(!status->text().contains(QStringLiteral("已保存")));
        page.refresh();
        QCOMPARE(volume->value(), 42);
    }

    void playbackDraftSurvivesRefreshUntilReverted()
    {
        PlaybackFixture fixture;
        AppSettingsPage page(fixture.bindings());
        auto* remember = control<QCheckBox>(page, "rememberPlaybackVolume");
        auto* volume = control<QSpinBox>(page, "startupPlaybackVolume");
        auto* queue = control<QCheckBox>(page, "restorePlaybackQueue");
        auto* position = control<QCheckBox>(page, "restorePlaybackPosition");
        auto* autoPlay = control<QCheckBox>(page, "autoResumePlayback");
        auto* revert = control<QPushButton>(page, "settingsRevertPlayback");
        auto* save = control<QPushButton>(page, "settingsSavePlayback");
        QVERIFY(remember && volume && queue && position && autoPlay && revert && save);
        remember->click();
        volume->setValue(66);
        queue->click();
        QVERIFY(!position->isEnabled());
        QVERIFY(!autoPlay->isEnabled());
        fixture.saved.startupVolume = 22;
        page.refresh();
        page.selectSection("server");
        page.selectSection("playback");
        QVERIFY(!remember->isChecked());
        QCOMPARE(volume->value(), 66);
        QVERIFY(!queue->isChecked());
        QVERIFY(save->isEnabled());
        QCOMPARE(fixture.saves, 0);
        revert->click();
        QVERIFY(remember->isChecked());
        QCOMPARE(volume->value(), 22);
        QVERIFY(queue->isChecked());
        QVERIFY(position->isEnabled());
        QVERIFY(autoPlay->isEnabled());
        QVERIFY(!save->isEnabled());
        QCOMPARE(fixture.saves, 0);
    }

    void readOnlyPlaybackRejectsEditsAndRechecksBeforeSaving()
    {
        PlaybackFixture fixture;
        fixture.writable = false;
        AppSettingsPage page(fixture.bindings());
        auto* editor = page.findChild<PlaybackPreferencesWidget*>();
        auto* remember = control<QCheckBox>(page, "rememberPlaybackVolume");
        auto* save = control<QPushButton>(page, "settingsSavePlayback");
        auto* status = control<QLabel>(page, "settingsSaveStatus");
        QVERIFY(editor && remember && save && status);
        QVERIFY(!editor->isEnabled());
        QVERIFY(!save->isEnabled());
        remember->click();
        save->click();
        QCOMPARE(fixture.saves, 0);
        QVERIFY(remember->isChecked());
        QVERIFY(status->text().contains(QStringLiteral("只读")));

        fixture.writable = true;
        page.refresh();
        remember->click();
        QVERIFY(save->isEnabled());
        fixture.writable = false; // Access can change after the form was rendered.
        save->click();
        QCOMPARE(fixture.saves, 0);
        QVERIFY(status->text().contains(QStringLiteral("无法保存")));
    }

    void unavailableServicesDisableTheirActions()
    {
        AppSettingsPage page(AppSettingsBindings{});
        for (const char* name : {"settingsDiscoverServers", "settingsAddServer", "settingsConnectServer",
                                 "settingsSyncServer", "settingsRefreshAudio", "settingsOpenData",
                                 "settingsOpenBackups", "settingsOpenExports"}) {
            auto* action = control<QPushButton>(page, name);
            QVERIFY(action);
            QVERIFY2(!action->isEnabled(), name);
        }
        for (const char* name : {"settingsServers", "settingsServerQuality", "settingsAudioOutput", "settingsTheme"}) {
            auto* combo = control<QComboBox>(page, name);
            QVERIFY(combo);
            QVERIFY2(!combo->isEnabled(), name);
        }
        auto* status = control<QLabel>(page, "settingsServerStatus");
        auto* help = control<QPlainTextEdit>(page, "settingsCommandHelp");
        QVERIFY(status && help);
        QVERIFY(status->text().contains(QStringLiteral("本地音乐")));
        QVERIFY(help->isReadOnly());
        QVERIFY(help->toPlainText().contains(QStringLiteral("尚未就绪")));
    }

    void serverAddressesAreValidatedBeforeSubmission()
    {
        FakeServers servers;
        AppSettingsBindings bindings;
        bindings.servers = &servers;
        AppSettingsPage page(bindings);
        auto* address = control<QLineEdit>(page, "settingsServerAddress");
        auto* add = control<QPushButton>(page, "settingsAddServer");
        auto* discover = control<QPushButton>(page, "settingsDiscoverServers");
        auto* notice = control<QLabel>(page, "settingsNotice");
        QVERIFY(address && add && discover && notice);
        page.selectSection("server");
        for (const auto& invalid : QStringList{"", "http://example.test:9001", "https://user:password@example.test",
                                              "https://example.test/music", "https://example.test?token=fake"}) {
            address->setText(invalid);
            add->click();
            QVERIFY(servers.addresses.isEmpty());
            QVERIFY(!notice->text().isEmpty());
        }
        address->setText(QStringLiteral(" 192.168.1.10:9001 "));
        QTest::keyClick(address, Qt::Key_Return);
        QCOMPARE(servers.addresses, QStringList{QStringLiteral("https://192.168.1.10:9001/")});
        QCOMPARE(address->text(), servers.addresses.first());
        QVERIFY(notice->text().contains(QStringLiteral("地址已提交")));
        discover->click();
        QCOMPARE(servers.discoveries, 1);
        servers.accepting = false;
        servers.publish();
        QVERIFY(!add->isEnabled());
        QVERIFY(!discover->isEnabled());
        add->click();
        discover->click();
        QCOMPARE(servers.addresses.size(), 1);
        QCOMPARE(servers.discoveries, 1);
    }

    void serverActionsFollowActualConnectionAndSyncState()
    {
        FakeServers servers;
        servers.value.servers = {onlineServer()};
        servers.value.activeServerId = "server-test";
        AppSettingsBindings bindings;
        bindings.servers = &servers;
        AppSettingsPage page(bindings);
        auto* connect = control<QPushButton>(page, "settingsConnectServer");
        auto* sync = control<QPushButton>(page, "settingsSyncServer");
        auto* status = control<QLabel>(page, "settingsServerStatus");
        QVERIFY(connect && sync && status);
        QVERIFY(connect->isEnabled());
        QVERIFY(sync->isEnabled());
        QVERIFY(status->text().contains("128"));
        connect->click();
        sync->click();
        QCOMPARE(servers.connections, QStringList{QStringLiteral("server-test")});
        QCOMPARE(servers.synchronizations, QStringList{QStringLiteral("server-test")});
        servers.value.syncing = true;
        servers.publish();
        QVERIFY(!sync->isEnabled());
        sync->click();
        QCOMPARE(servers.synchronizations.size(), 1);
        servers.value.syncing = false;
        servers.value.servers[0].state = LanLibraryServerState::Connecting;
        servers.publish();
        QVERIFY(!connect->isEnabled());
        QVERIFY(!sync->isEnabled());
        servers.value.servers[0].state = LanLibraryServerState::Offline;
        servers.publish();
        QVERIFY(connect->isEnabled());
        QVERIFY(!sync->isEnabled());
        servers.value.servers[0].state = LanLibraryServerState::Online;
        servers.publish();
        QVERIFY(sync->isEnabled());
        servers.accepting = false;
        servers.publish();
        QVERIFY(!connect->isEnabled());
        QVERIFY(!sync->isEnabled());
    }

    void failedQualityChangeRollsBackToReportedProfile()
    {
        FakeServers servers;
        servers.saveQuality = false;
        AppSettingsBindings bindings;
        bindings.servers = &servers;
        AppSettingsPage page(bindings);
        auto* quality = control<QComboBox>(page, "settingsServerQuality");
        auto* notice = control<QLabel>(page, "settingsNotice");
        QVERIFY(quality && notice);
        const int high = quality->findData("high");
        QVERIFY(high >= 0);
        quality->setCurrentIndex(high);
        quality->activated(high);
        QCOMPARE(servers.qualityRequests, QStringList{QStringLiteral("high")});
        QCOMPARE(quality->currentData().toString(), QStringLiteral("auto"));
        QVERIFY(notice->text().contains(QStringLiteral("未能应用")));
        servers.saveQuality = true;
        quality->setCurrentIndex(high);
        quality->activated(high);
        QCOMPARE(quality->currentData().toString(), QStringLiteral("high"));
        QVERIFY(notice->text().contains(QStringLiteral("已应用")));
    }

    void shortcutEntriesRequestHostNavigationWithoutOpeningExternalApps()
    {
        AppSettingsBindings bindings;
        bindings.commands = [] { return QJsonArray{QJsonObject{{"name", "next"}, {"description", QStringLiteral("下一首")}}}; };
        AppSettingsPage page(bindings);
        QSignalSpy navigate(&page, &AppSettingsPage::navigateRequested);
        QSignalSpy back(&page, &AppSettingsPage::backRequested);
        const QList<QPair<QString, QString>> destinations{
            {"settingsOpenServer", "server"}, {"settingsOpenAssistant", "assistant"},
            {"settingsOpenPet", "desktop-pet"}, {"settingsOpenVoice", "voice"},
            {"settingsOpenPlugins", "plugins"}, {"settingsOpenTheme", "theme"},
            {"settingsOpenDownloads", "downloads"}};
        for (const auto& destination : destinations) {
            auto* action = page.findChild<QPushButton*>(destination.first);
            QVERIFY(action);
            action->click();
            QCOMPARE(navigate.size(), 1);
            QCOMPARE(navigate.takeFirst().first().toString(), destination.second);
        }
        auto* backButton = control<QPushButton>(page, "settingsBackButton");
        auto* help = control<QPlainTextEdit>(page, "settingsCommandHelp");
        QVERIFY(backButton && help);
        backButton->click();
        QCOMPARE(back.size(), 1);
        QVERIFY(help->toPlainText().contains("/next"));
        QVERIFY(help->toPlainText().contains(QStringLiteral("下一首")));
    }

    void audioOutputUpdatesDoNotPretendPendingSelectionSucceeded()
    {
        FakeAudio audio;
        const AudioOutputKey speakers{"wasapi", "speakers", false};
        const AudioOutputKey missing{"wasapi", "unplugged", false};
        audio.value.state = AudioOutputState::Ready;
        audio.value.desired = speakers;
        audio.value.applied = speakers;
        audio.value.devices = {{speakers, QStringLiteral("扬声器"), "WASAPI", true},
                               {missing, QStringLiteral("已拔出的设备"), "WASAPI", false}};
        AppSettingsBindings bindings;
        bindings.audio = &audio;
        AppSettingsPage page(bindings);
        auto* outputs = control<QComboBox>(page, "settingsAudioOutput");
        auto* refresh = control<QPushButton>(page, "settingsRefreshAudio");
        QVERIFY(outputs && refresh);
        QCOMPARE(outputs->count(), 2); // Default plus the connected device.
        QVERIFY(outputs->currentData().value<AudioOutputKey>() == speakers);
        QVERIFY(outputs->isEnabled());
        refresh->click();
        QCOMPARE(audio.refreshes, 1);
        outputs->setCurrentIndex(0);
        outputs->activated(0);
        QCOMPARE(audio.selections.size(), 1);
        QVERIFY(audio.selections.first().systemDefault);
        audio.value.state = AudioOutputState::Applying;
        audio.publish();
        QVERIFY(!outputs->isEnabled());
        bool pendingVisible = false;
        for (auto* label : page.findChildren<QLabel*>())
            pendingVisible |= label->text().contains(QStringLiteral("等待播放器确认"));
        QVERIFY(pendingVisible);
        audio.value.state = AudioOutputState::Failed;
        audio.value.errorText = QStringLiteral("测试设备切换失败，已保留扬声器");
        audio.publish();
        QVERIFY(outputs->currentData().value<AudioOutputKey>() == speakers);
        bool failureVisible = false;
        for (auto* label : page.findChildren<QLabel*>())
            failureVisible |= label->text() == audio.value.errorText;
        QVERIFY(failureVisible);
        audio.value.desired = missing;
        audio.value.errorText.clear();
        audio.publish();
        QVERIFY(outputs->currentData().value<AudioOutputKey>() == missing);
        QVERIFY(outputs->currentText().contains(QStringLiteral("当前不可用")));
    }

    void moduleHistoryReturnsThroughSettingsAndSkipsUnloadedPages()
    {
        QStackedWidget stack;
        auto* local = new QWidget;
        auto* settings = new QWidget;
        auto* plugin = new QWidget;
        stack.addWidget(local);
        stack.addWidget(settings);
        stack.addWidget(plugin);
        stack.setCurrentWidget(local);
        PageNavigationHistory history;
        const auto visit = [&](QWidget* target) {
            history.record(stack.currentWidget(), target);
            stack.setCurrentWidget(target);
        };
        visit(settings);
        visit(settings); // Reopening settings must not create a self-return.
        visit(plugin);
        QCOMPARE(history.takePrevious(&stack, local), settings);
        stack.setCurrentWidget(settings);
        QCOMPARE(history.takePrevious(&stack, local), local);
        stack.setCurrentWidget(local);
        QCOMPARE(history.takePrevious(&stack, local), local);

        visit(settings);
        visit(plugin);
        QPointer<QWidget> unloaded = settings;
        delete settings;
        QVERIFY(unloaded.isNull());
        QCOMPARE(history.takePrevious(&stack, local), local);
        stack.setCurrentWidget(local);
        auto* detached = new QWidget;
        stack.addWidget(detached);
        visit(detached);
        visit(plugin);
        stack.removeWidget(detached); // Alive but no longer a routable page.
        QCOMPARE(history.takePrevious(&stack, local), local);
        delete detached;
        history.clear();
        QCOMPARE(history.takePrevious(&stack, local), local);
    }

    void settingsTabsFitCompactWindowsAndOptionallyExportScreenshots()
    {
        PlaybackFixture playback;
        FakeServers servers;
        FakeAudio audio;
        FakeThemes themes;
        servers.value.servers = {onlineServer()};
        servers.value.activeServerId = "server-test";
        audio.value.state = AudioOutputState::Ready;
        auto bindings = playback.bindings();
        bindings.servers = &servers;
        bindings.audio = &audio;
        bindings.themes = &themes;
        bindings.commands = [] { return QJsonArray{
            QJsonObject{{"name", "next"}, {"description", QStringLiteral("播放下一首歌曲")}},
            QJsonObject{{"name", "volume.set"}, {"description", QStringLiteral("调整播放器音量")}}}; };
        // Synthetic display-only paths; no directory button is activated.
        bindings.dataDirectory = QStringLiteral("C:/Example/Kzplayer/Data");
        bindings.backupDirectory = QStringLiteral("C:/Example/Kzplayer/Backups");
        bindings.exportDirectory = QStringLiteral("C:/Example/Kzplayer/Exports");
        AppSettingsPage page(bindings);
        auto* tabs = control<QTabWidget>(page, "settingsTabs");
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 5);
        const auto output = qEnvironmentVariable("QTMUSIC_SETTINGS_SCREENSHOT_DIR");
        if (!output.isEmpty()) QVERIFY(QDir().mkpath(output));
        const QStringList sections{"playback", "server", "assistant", "appearance", "data"};
        for (const auto& theme : QStringList{"studio_light", "stage_dark"}) {
            ThemeRuntime::instance().apply(*qApp, QtMusicTheme::themeById(theme));
            for (const auto size : {QSize(900, 650), QSize(720, 560)}) {
                page.resize(size);
                page.show();
                for (int i = 0; i < sections.size(); ++i) {
                    page.selectSection(sections[i]);
                    QTest::qWait(20);
                    QCOMPARE(page.size(), size);
                    QCOMPARE(tabs->currentIndex(), i);
                    auto* scroll = qobject_cast<QScrollArea*>(tabs->currentWidget());
                    QVERIFY(scroll && scroll->widget());
                    QVERIFY2(scroll->widget()->width() <= scroll->viewport()->width(), qPrintable(sections[i]));
                    for (auto* action : scroll->widget()->findChildren<QPushButton*>()) {
                        if (!action->isVisibleTo(&page)) continue;
                        QVERIFY2(action->width() >= action->minimumSizeHint().width(), qPrintable(action->objectName()));
                    }
                    if (!output.isEmpty()) {
                        const QString path = QDir(output).filePath(QStringLiteral("settings-%1-%2-%3x%4.png")
                            .arg(theme, sections[i]).arg(size.width()).arg(size.height()));
                        QVERIFY2(page.grab().save(path), qPrintable(path));
                    }
                }
            }
        }
        ThemeRuntime::instance().apply(*qApp, QtMusicTheme::themeById("studio_light"));
    }
};

QTEST_MAIN(AppSettingsPageTest)
#include "tst_appsettingspage.moc"
