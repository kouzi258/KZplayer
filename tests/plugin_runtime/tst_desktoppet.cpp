#include "plugins/desktop_pet/desktoppetplugin.h"
#include "plugins/desktop_pet/desktoppetwindow.h"
#include "plugins/desktop_pet/petpreview.h"
#include "plugins/desktop_pet/stickerpopup.h"
#include "plugins/desktop_pet/petchatpopup.h"
#include "interface/IHostAssistantChat.h"
#include "interface/IHostAssistantPresence.h"
#include "interface/IPluginLifecycleParticipant.h"
#include <QPropertyAnimation>
#include "widgets/musiclineedit.h"
#include "music_commands/musiccommandruntime.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include "pluginconfigmanager.h"
#include "plugineventbus.h"
#include "themeruntime.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QDir>
#include <QDirIterator>
#include <QEnterEvent>
#include <QEventLoop>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFontDatabase>
#include <QLabel>
#include <QImageReader>
#include <QSemaphore>
#include <QThreadPool>
#include <atomic>
#include <QInputMethodEvent>
#include <QMenu>
#include <QMetaMethod>
#include <QMovie>
#include <QPainter>
#include <QPluginLoader>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QTabWidget>
#include <QScopeGuard>
#include <QSet>
#include <QSignalSpy>
#include <QTextBrowser>
#include <QTextBlock>
#include <QTextLayout>
#include <QWheelEvent>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cmath>
#include <limits>

using DesktopPet::Action;
using DesktopPet::Sticker;

/// Fraction of pixels in which two frames differ by more than a rounding step.
///
/// Both sides are compared as premultiplied pixels, which is the only common
/// ground: QMovie hands back a pixmap (already premultiplied) while QImageReader
/// hands back straight alpha, and unpremultiplying a nearly transparent pixel
/// multiplies its rounding error by 255 -- enough to make an identical drawing
/// look like a different one.
double drawingDifference(const QImage& a, const QImage& b)
{
    if (a.isNull() || b.isNull() || a.size() != b.size()) return 1.0;
    const QImage left = a.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage right = b.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    // Scan lines, not QImage::pixel(). The accessor is documented as slow and it
    // shows: scoring one drawing against 81 clip frames through it costs seconds,
    // which is long enough to run a clip's hold out from under the test that is
    // measuring it. Reading rows straight out of the buffer is a few milliseconds.
    long differing = 0;
    for (int y = 0; y < left.height(); ++y) {
        const QRgb* l = reinterpret_cast<const QRgb*>(left.constScanLine(y));
        const QRgb* r = reinterpret_cast<const QRgb*>(right.constScanLine(y));
        for (int x = 0; x < left.width(); ++x) {
            const QRgb p = l[x];
            const QRgb q = r[x];
            const int delta = qMax(qMax(qAbs(qRed(p) - qRed(q)), qAbs(qGreen(p) - qGreen(q))),
                                   qMax(qAbs(qBlue(p) - qBlue(q)), qAbs(qAlpha(p) - qAlpha(q))));
            if (delta > 8) ++differing;
        }
    }
    return double(differing) / (double(left.width()) * double(left.height()));
}

/// Two poses of the same character move tens of percent of it; two decodes of
/// the same drawing round differently in a hairline along the silhouette.
constexpr double kSameDrawingLimit = 0.005;
bool sameDrawing(const QImage& a, const QImage& b)
{
    return drawingDifference(a, b) < kSameDrawingLimit;
}

/// First or last drawing of a bundled clip, straight out of the resource reader.
QImage edgeFrame(const QString& resource, bool last)
{
    QImageReader reader(resource);
    if (!reader.canRead()) return QImage();
    QImage image;
    for (int frame = 0; frame < reader.imageCount(); ++frame) {
        image = reader.read();
        if (!last) break;
    }
    return image;
}

class PetHost final : public QObject, public IBasePlugin, public IHostCapabilityProvider
{
    Q_OBJECT
    Q_INTERFACES(IBasePlugin IHostCapabilityProvider)
public:
    BasicEventBus events;
    BasicConfigManager config;
    QTemporaryDir directory;
    QObject* commands = nullptr;
    QObject* assistant = nullptr;
    QObject voice;
    QObject* hostCapability(const QString& capability) const override
    {
        if (capability == PluginCapabilities::AssistantChat) return assistant;
        if (capability == PluginCapabilities::AssistantVoice) return const_cast<QObject*>(&voice);
        return capability == PluginCapabilities::MusicCommands ? commands : nullptr;
    }
    PetHost() { config.load(directory.filePath(QStringLiteral("plugin.ini"))); }
    QString name() const override { return {}; }
    QString version() const override { return {}; }
    QString description() const override { return {}; }
    QString author() const override { return {}; }
    QStringList dependencies() const override { return {}; }
    void setCore(IBasePlugin*) override {}
    IBasePlugin* core() const override { return nullptr; }
    IBaseEventBus* eventManager() const override { return const_cast<BasicEventBus*>(&events); }
    IConfigManager* configManager() const override { return const_cast<BasicConfigManager*>(&config); }
    IDatabaseManager* databaseManager() const override { return nullptr; }
    ILogManager* logManager() const override { return nullptr; }
    IHttpClientManager* httpClientManager() const override { return nullptr; }
    IThemeManager* themeManager() const override { return nullptr; }
    bool initialize() override { return true; }
    bool startPlugin() override { return true; }
    bool stopPlugin() override { return true; }
    void cleanup() override {}
};

class FakePetChat final : public QObject, public IHostAssistantChat, public IHostAssistantPresence
{
    Q_OBJECT
    Q_INTERFACES(IHostAssistantChat IHostAssistantPresence)
public:
    QJsonArray turns;
    QJsonObject greeting;
    bool busy = false;
    int cancellations = 0;
    QJsonArray history() const override { return turns; }
    QJsonObject chatState() const override { return {{"busy",busy},{"configured",true},{"writable",true},{"greeting",greeting},{"status",QStringLiteral("小汐正在想怎么回答你…")}}; }
    bool sendMessage(const QString& text, QString* = nullptr) override {
        if (busy) return false;
        busy = true;
        turns.append(QJsonObject{{"id",QString::number(turns.size()+1)},{"user",text},{"state","pending"}});
        emit changed(); return true;
    }
    void complete(const QString& reply,const QString& emotion="happy",const QString& action="none") {
        auto turn = turns.last().toObject();
        turn.insert("action",action); turn.insert("reply",reply); turn.insert("emotion",emotion); turn.insert("bubble",true); turn.insert("state","complete");
        turns.replace(turns.size()-1,turn); busy=false; emit changed();
    }
    bool sendIdleHeartbeat() override {
        if (!sendMessage("hidden heartbeat")) return false;
        auto turn = turns.last().toObject(); turn.insert("kind","heartbeat");
        turns.replace(turns.size()-1,turn); emit changed(); return true;
    }
    void cancelIdleHeartbeat() override {
        if (busy && turns.last().toObject().value("kind") == "heartbeat") cancelReply();
    }
    void cancelReply() override { if (busy) {
        ++cancellations; busy=false;
        auto turn = turns.last().toObject(); turn.insert("state","cancelled");
        turns.replace(turns.size()-1,turn); emit changed();
    } }
    QMetaObject::Connection observeChat(QObject* context,std::function<void()> callback) override {
        return connect(this,&FakePetChat::changed,context,std::move(callback));
    }
signals:
    void changed();
};

class PetVoiceEvents : public QObject
{
    Q_OBJECT
public:
    QList<QVariantMap> spoken, cancelled, configured;
public slots:
    void onEvent(const QString& type, const QVariantMap& payload)
    {
        QVariantMap copy = payload;
        for (auto it = copy.begin(); it != copy.end(); ++it) if (it->metaType() == QMetaType::fromType<QString>()) {
            auto value = it->toString(); value.detach(); *it = value;
        }
        if (type == PluginEvents::AssistantVoiceSpeak) spoken.append(copy);
        if (type == PluginEvents::AssistantVoiceCancel) cancelled.append(copy);
        if (type == PluginEvents::AssistantVoiceConfigure) configured.append(copy);
    }
};

class DesktopPetTest : public QObject
{
    Q_OBJECT
    QPluginLoader m_plugin;

private slots:
    void init()
    {
        // The unload tests release this same handle. Restore the resources
        // lazily so each test also works by itself or in a different order.
        if (!m_plugin.isLoaded())
            QVERIFY2(m_plugin.load(), qPrintable(m_plugin.errorString()));
    }

    void cleanupTestCase()
    {
        if (m_plugin.isLoaded())
            QVERIFY2(m_plugin.unload(), qPrintable(m_plugin.errorString()));
    }

    void idleTimelineSleepsWakesAndSendsOnlyOneHeartbeat()
    {
        DesktopPet::Animation animation;
        animation.advance(119);
        QCOMPARE(animation.action(), Action::Idle);
        animation.interact(Action::Cheer, 10, false);
        animation.advance(1);
        QCOMPARE(animation.action(), Action::Sleep); // Automatic motions cannot postpone sleep.
        animation.advance(119);
        QCOMPARE(animation.action(), Action::Sleep);
        animation.advance(1);
        QCOMPARE(animation.action(), Action::Wake);
        animation.advance(3);
        QCOMPARE(animation.action(), Action::Idle);
        animation.advance(56);
        QVERIFY(!animation.takeHeartbeat());
        animation.advance(1);
        QVERIFY(animation.takeHeartbeat());
        animation.advance(900);
        QVERIFY(!animation.takeHeartbeat());
        animation.noteInteraction();
        animation.advance(300);
        QVERIFY(animation.takeHeartbeat());
        animation.setPlayback(1,true);
        animation.setDanceEnabled(false);
        animation.advance(900);
        QCOMPARE(animation.idleSeconds(),0.0);
        QVERIFY(!animation.takeHeartbeat());
        QCOMPARE(animation.action(),Action::Idle);
        animation.setPlayback(1,false);
        animation.advance(120);
        QCOMPARE(animation.action(),Action::Sleep);
        animation.interact(Action::Pet);
        QCOMPARE(animation.idleSeconds(),0.0);
    }

    void heartbeatShowsOnlyHerReplyShakesAndRunsActionOnce()
    {
        FakePetChat runtime;
        DesktopPetWindow window;
        window.chatPopup()->setAssistantCapabilityObject(&runtime);
        window.show();
        auto* popup = window.chatPopup();
        QSignalSpy actions(popup, &PetChatPopup::actionRequested);
        QVERIFY(popup->requestIdleHeartbeat());
        runtime.complete(QStringLiteral("睡醒啦，来摸摸小鲸鱼嘛～"),"happy","cheer");
        QCOMPARE(window.action(),Action::Cheer);
        QCOMPARE(actions.count(),1);
        auto* toast = popup->findChild<QWidget*>("petReplyToast");
        QVERIFY(toast && toast->isVisible());
        QVERIFY(toast->testAttribute(Qt::WA_ShowWithoutActivating));
        auto* shake = toast->findChild<QPropertyAnimation*>("petAttentionShake");
        QVERIFY(shake);
        const auto origin = shake->startValue().toPoint();
        QTRY_VERIFY_WITH_TIMEOUT(!toast->findChild<QPropertyAnimation*>("petAttentionShake"),1000);
        QCOMPARE(toast->pos(),origin);
        emit runtime.changed();
        QCOMPARE(actions.count(),1);
        popup->openNear(window.geometry());
        QVERIFY(!popup->findChild<QWidget*>("petUserBubble"));
        QVERIFY(popup->findChild<QWidget*>("petAssistantBubble"));
        window.hide();
    }

    void activityAndMusicCancelHeartbeatButKeepUserConversations()
    {
        FakePetChat runtime;
        DesktopPetWindow window;
        window.chatPopup()->setAssistantCapabilityObject(&runtime);
        window.show();
        QVERIFY(window.chatPopup()->requestIdleHeartbeat());
        window.noteUserActivity();
        QCOMPARE(runtime.cancellations,1);
        QVERIFY(window.chatPopup()->requestIdleHeartbeat());
        window.setPlayback(1,true,"song");
        QCOMPARE(runtime.cancellations,2);
        window.setPlayback(1,false,"song");
        QVERIFY(window.chatPopup()->requestIdleHeartbeat());
        window.dockToEdge(DesktopPetWindow::DockEdge::Left);
        QCOMPARE(runtime.cancellations,3);
        window.undock();
        QVERIFY(runtime.sendMessage("你好"));
        window.noteUserActivity();
        QCOMPARE(runtime.cancellations,3);
        window.hide();
    }

    void modelReplyCanReactDuringMusicWithoutCountingAsUserActivity()
    {
        FakePetChat runtime;
        DesktopPetWindow window;
        window.chatPopup()->setAssistantCapabilityObject(&runtime);
        window.show();
        window.setPlayback(1,true,"song");
        QVERIFY(runtime.sendMessage("这首歌真好听"));
        runtime.complete("我也喜欢～","happy","cheer");
        QCOMPARE(window.action(),Action::Cheer);
        window.setPlayback(1,true,"song"); // Periodic host snapshots cannot erase her reply reaction.
        QCOMPARE(window.action(),Action::Cheer);
        DesktopPet::Animation animation;
        animation.advance(300);
        QVERIFY(animation.takeHeartbeat());
        animation.interact(Action::Cheer,6.4,false,true);
        animation.advance(7);
        QVERIFY(!animation.takeHeartbeat());
        QCOMPARE(animation.idleSeconds(),307.0);
        window.hide();
    }

    void inlineActionsLeaveHiddenCompanionAndAudioUntouched()
    {
        PetHost host;
        host.config.set("DesktopPet/v1/visible", false);
        DesktopPetPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = plugin.widget();
        auto* actor = page->findChild<PetPreview*>();
        auto* feed = page->findChild<QPushButton*>("petQuickFeed");
        auto* visible = page->findChild<QCheckBox*>("petVisible");
        auto* tabs = page->findChild<QTabWidget*>("petSettingsTabs");
        QVERIFY(actor && feed && visible && tabs);
        auto* local = actor->findChild<DesktopPet::PetClipPlayer*>();
        auto* bubble = actor->findChild<StickerPopup*>("petInlineSticker");
        QVERIFY(local && bubble && !bubble->isWindow());
        QVERIFY(!local->movie());
        DesktopPetWindow* pet = nullptr;
        for (auto* w : QApplication::topLevelWidgets())
            if (auto* p = qobject_cast<DesktopPetWindow*>(w)) pet = p;
        QVERIFY(pet && !pet->isVisible());
        const QPoint origin = pet->pos();
        QSignalSpy visibility(pet, &DesktopPetWindow::visibilityChanged);
        QSignalSpy placement(pet, &DesktopPetWindow::placementChanged);
        page->resize(800,580);
        page->show();
        QTRY_VERIFY(local->movie());
        QCOMPARE(local->action(),Action::Idle);
        QTest::mouseClick(actor,Qt::LeftButton);
        QCOMPARE(local->action(),Action::Pet);
        QVERIFY(bubble->active() && bubble->isVisible());
        QCOMPARE(bubble->property("expression").toString(), QStringLiteral("happy"));
        feed->click();
        QVERIFY(local->inEntry());
        QCOMPARE(bubble->property("expression").toString(), QStringLiteral("joy"));
        auto* entry = local->movie();
        for (const auto mood : DesktopPet::allStickers()) {
            const auto key = DesktopPet::stickerName(mood);
            auto* choice = page->findChild<QAbstractButton*>(QStringLiteral("petMood-") + key);
            QVERIFY(choice && !choice->accessibleName().isEmpty());
            QTest::keyClick(choice, Qt::Key_Space);
            QCOMPARE(bubble->property("expression").toString(), key);
            QCOMPARE(local->movie(), entry);
            QVERIFY(actor->rect().contains(bubble->geometry()));
        }
        QTRY_VERIFY_WITH_TIMEOUT(local->returning(),12000);
        QTRY_COMPARE_WITH_TIMEOUT(local->action(),Action::Idle,6000);
        tabs->setCurrentIndex(1);
        auto* choice = page->findChild<QComboBox*>("petGestureChoice");
        auto* play = page->findChild<QPushButton*>("petPreviewGesture");
        QVERIFY(choice && play);
        for (const auto action : DesktopPet::allGestures()) {
            choice->setCurrentIndex(choice->findData(int(action)));
            play->click();
            QCOMPARE(local->action(), action);
            QVERIFY(local->movie() && !local->movie()->currentPixmap().isNull());
        }
        choice->setCurrentIndex(choice->findData(-1));
        play->click();
        QCOMPARE(local->movie()->objectName(),QStringLiteral("petClip-peek-top"));
        QVERIFY(!bubble->isVisible());
        auto* touch = page->findChild<QPushButton*>("petQuickTouch");
        QVERIFY(touch);
        page->findChild<QPushButton*>("petAction5")->click();
        QCOMPARE(local->action(),Action::Sleep);
        QCOMPARE(touch->text(),QStringLiteral("叫醒她"));
        QTest::mouseClick(actor,Qt::LeftButton);
        QCOMPARE(local->action(),Action::Wake);
        QCOMPARE(touch->text(),QStringLiteral("摸摸头"));
        QCOMPARE(pet->pos(),origin);
        QVERIFY(!pet->isVisible() && !pet->animationRunning() && !visible->isChecked());
        QCOMPARE(visibility.count(),0);
        QCOMPARE(placement.count(),0);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame),0);
        page->hide();
        QVERIFY(!local->movie() && !bubble->active());
        plugin.stopPlugin();
        QVERIFY(!host.config.get("DesktopPet/v1/visible").toBool());
    }

    void livePageSharesTheDesktopPlayerAndReturnsToPreview()
    {
        PetHost host;
        DesktopPetPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = plugin.widget();
        auto* actor = page->findChild<PetPreview*>();
        auto* visible = page->findChild<QCheckBox*>("petVisible");
        auto* pixels = page->findChild<QLabel*>("petSizeValue");
        QVERIFY(actor && visible && pixels);
        auto* local = actor->findChild<DesktopPet::PetClipPlayer*>();
        auto* bubble = actor->findChild<StickerPopup*>("petInlineSticker");
        DesktopPetWindow* pet = nullptr;
        for (auto* w : QApplication::topLevelWidgets())
            if (auto* p = qobject_cast<DesktopPetWindow*>(w)) pet = p;
        QVERIFY(local && bubble && pet && pet->isVisible());
        page->resize(840,560);
        page->show();
        QCoreApplication::processEvents();
        QVERIFY(!local->movie());
        page->findChild<QPushButton*>("petQuickTouch")->click();
        QCOMPARE(pet->action(),Action::Pet);
        QVERIFY(bubble->isVisible() && pet->stickerVisible());
        pet->perform(Action::Cheer);
        QCOMPARE(bubble->property("expression").toString(),QStringLiteral("joy"));
        page->findChild<QAbstractButton*>("petMood-cry")->click();
        QCOMPARE(pet->action(),Action::Cheer);
        QCOMPARE(bubble->property("expression").toString(),QStringLiteral("cry"));
        QCOMPARE(pet->findChild<StickerPopup*>()->property("expression").toString(),QStringLiteral("cry"));
        QVERIFY(!local->movie());
        pet->setPetSize(278);
        QCOMPARE(pixels->text(),QStringLiteral("278 px"));
        QCOMPARE(page->findChild<QSlider*>("petSize")->value(),278);
        visible->click();
        QVERIFY(local->movie() && !pet->isVisible());
        QVERIFY(!bubble->isVisible());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame),0);
        host.events.publish(PluginEvents::MusicPlaybackSnapshot,
            {{"sessionId",15},{"playing",true},{"title",QStringLiteral("星星 <b>测试</b>")}},
            IBaseEventBus::PublishMode::Sync);
        QCOMPARE(local->action(),Action::Dance);
        auto* song = page->findChild<QLabel*>("petStatus");
        QVERIFY(song && song->text().contains(QStringLiteral("<b>测试</b>")));
        QCOMPARE(song->textFormat(),Qt::PlainText);
        auto* tabs = page->findChild<QTabWidget*>("petSettingsTabs");
        auto* gentle = page->findChild<QPushButton*>("petDefaultDance");
        auto* step = page->findChild<QPushButton*>("petDancePreset-side-step");
        auto* wave = page->findChild<QPushButton*>("petDancePreset-hand-wave");
        QVERIFY(tabs && gentle && step && wave);
        tabs->setCurrentIndex(2);
        QVERIFY(gentle->isChecked() && !step->isChecked() && !wave->isChecked());
        QList<QImage> poses;
        for (const auto* button : {gentle,step,wave}) {
            const auto pose = button->icon().pixmap(button->iconSize()).toImage();
            QVERIFY(!pose.isNull() && !poses.contains(pose));
            poses.append(pose);
        }
        wave->click();
        QVERIFY(!gentle->isChecked() && !step->isChecked() && wave->isChecked());
        step->click();
        QVERIFY(!gentle->isChecked() && step->isChecked() && !wave->isChecked());
        QCOMPARE(host.config.get("DesktopPet/v1/danceGif").toString(),
                 QStringLiteral(":/desktop_pet/dance-side-step.webp"));
        QCOMPARE(local->movie()->objectName(),QStringLiteral("petPreviewDance"));
        QVERIFY(!pet->isVisible());
        tabs->setCurrentIndex(0);
        visible->click();
        QVERIFY(pet->isVisible() && !local->movie());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame),1);
        page->hide();
        QVERIFY(pet->isVisible() && pet->animationRunning());
        QVERIFY(plugin.stopPlugin());
    }

    void previewIgnoresPreviousDecodersAndRecoversFromDanceErrors()
    {
        DesktopPet::PetClipPlayer clips;
        QSignalSpy landed(&clips, &DesktopPet::PetClipPlayer::landed);
        clips.play(Action::Dance, false, QStringLiteral("/missing/dance.webp"));
        QVERIFY(clips.movie());
        QCOMPARE(clips.movie()->objectName(),QStringLiteral("petClip-dance-in"));
        for (int i = 0; i < 24; ++i) {
            auto* previous = clips.movie();
            clips.play(i % 2 ? Action::Pet : Action::Feed);
            QVERIFY(clips.movie() && clips.movie() != previous);
            QCOMPARE(previous->state(),QMovie::NotRunning);
            // A queued completion from the outgoing take must not advance the new one.
            previous->finished();
            QCOMPARE(clips.inEntry(),i % 2 == 0);
            QVERIFY(!clips.settled());
        }
        clips.play(Action::Dance,false,QStringLiteral(":/desktop_pet/dance-side-step.webp"));
        auto* custom = clips.movie();
        QVERIFY(custom && custom->objectName() == QStringLiteral("petPreviewDance"));
        custom->error(QImageReader::InvalidDataError);
        custom->finished();
        QVERIFY(clips.movie() && clips.movie() != custom);
        QCOMPARE(clips.movie()->objectName(),QStringLiteral("petClip-dance-in"));
        QCOMPARE(landed.count(),0);
        QTRY_COMPARE(clips.findChildren<QMovie*>().size(),1);
        clips.clear();
        QTRY_VERIFY(clips.findChildren<QMovie*>().isEmpty());
    }

    void previewSuspendsWhenOffscreenOrReduced()
    {
        PetHost host;
        host.config.set("DesktopPet/v1/visible", false);
        DesktopPetPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        auto* page = qobject_cast<QScrollArea*>(plugin.widget());
        QVERIFY(page);
        const auto motion = qApp->property("qtMusicReducedMotion");
        const auto restore = qScopeGuard([&]{ qApp->setProperty("qtMusicReducedMotion",motion); });
        qApp->setProperty("qtMusicReducedMotion",false);
        page->resize(720,270);
        page->show();
        auto* actor = page->findChild<PetPreview*>();
        QVERIFY(actor);
        auto* local = actor->findChild<DesktopPet::PetClipPlayer*>();
        auto* turn = actor->findChild<QVariantAnimation*>("petPreviewTurn");
        auto* mood = page->findChild<QAbstractButton*>("petMood-joy");
        auto* bubble = actor->findChild<StickerPopup*>();
        QVERIFY(local && turn && mood && bubble);
        QTRY_VERIFY(local->movie());
        QEnterEvent enter({50,50},{50,50},{50,50});
        QApplication::sendEvent(actor,&enter);
        turn->setCurrentTime(4*turn->duration()+150);
        QCOMPARE(turn->state(),QAbstractAnimation::Running);
        const qreal angle = turn->currentValue().toReal();
        QVERIFY(angle > 0 && angle < 360);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(actor,&leave);
        QCOMPARE(turn->state(),QAbstractAnimation::Stopped);
        QApplication::sendEvent(actor,&enter);
        QCOMPARE(turn->startValue().toReal(),angle);
        QApplication::sendEvent(actor,&leave);
        auto* scroll = page->verticalScrollBar();
        QTRY_VERIFY(scroll->maximum()>170);
        scroll->setValue(scroll->maximum());
        QVERIFY(!local->movie());
        mood->click();
        QCOMPARE(scroll->value(),0);
        QVERIFY(local->movie() && bubble->isVisible());
        qApp->setProperty("qtMusicReducedMotion",true);
        QVERIFY(!local->movie());
        actor->click();
        QVERIFY(local->movie() && local->action() == Action::Pet);
        QCOMPARE(turn->state(),QAbstractAnimation::Stopped);
        QTRY_VERIFY_WITH_TIMEOUT(!local->movie(),9000);
        mood->click();
        QCOMPARE(bubble->stickerOpacity(),1.);
        QCOMPARE(bubble->stickerScale(),1.);
        qApp->setProperty("qtMusicReducedMotion",false);
        QVERIFY(local->movie());
        QVERIFY(plugin.stopPlugin());
        QVERIFY(!local->movie() && !bubble->active());
        QVERIFY(plugin.startPlugin());
        QVERIFY(local->movie());
        QPointer<PetPreview> guard(actor);
        plugin.cleanup();
        QVERIFY(guard.isNull());
    }

    void settingsPagePreviewsEveryNewAction()
    {
        PetHost host;
        DesktopPetPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        const auto cleanup = qScopeGuard([&] { plugin.stopPlugin(); });
        auto* choice = plugin.widget()->findChild<QComboBox*>("petGestureChoice");
        auto* preview = plugin.widget()->findChild<QPushButton*>("petPreviewGesture");
        QVERIFY(choice && preview);
        DesktopPetWindow* pet = nullptr;
        for (auto* widget : QApplication::topLevelWidgets())
            if (auto* candidate = qobject_cast<DesktopPetWindow*>(widget)) pet = candidate;
        QVERIFY(pet);
        QCOMPARE(choice->count(), DesktopPet::allGestures().size() + 1);
        for (const auto gesture : DesktopPet::allGestures()) {
            const int index = choice->findData(int(gesture));
            QVERIFY(index >= 0);
            choice->setCurrentIndex(index);
            preview->click();
            QCOMPARE(pet->action(), gesture);
            QVERIFY(!pet->currentSprite().isNull());
        }
        choice->setCurrentIndex(choice->findData(-1));
        preview->click();
        QCOMPARE(pet->dockedEdge(), DesktopPetWindow::DockEdge::Bottom);
        QCOMPARE(host.config.get("DesktopPet/v1/dockEdge").toInt(), 3);
    }

    void bottomEdgeDocksButTopStaysOnDesktop()
    {
        DesktopPetWindow pet;
        pet.show();
        const auto area = QGuiApplication::primaryScreen()->availableGeometry();
        for (const bool bottom : {false, true}) {
            pet.resetPosition();
            pet.move(area.center()-pet.rect().center());
            const QPoint local = pet.rect().center();
            const QPoint from = pet.mapToGlobal(local);
            const QPoint to(from.x(), bottom ? area.bottom()+80 : area.top()-80);
            QTest::mousePress(&pet, Qt::LeftButton, Qt::NoModifier, local);
            QMouseEvent move(QEvent::MouseMove,QPointF(local+to-from),QPointF(to),
                             Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(&pet,&move);
            QTest::mouseRelease(&pet,Qt::LeftButton,Qt::NoModifier,pet.rect().center());
            QCOMPARE(pet.dockedEdge(), bottom ? DesktopPetWindow::DockEdge::Bottom
                                              : DesktopPetWindow::DockEdge::None);
        }
        pet.hide();
    }

    void sidePeeksKeepTheirAspectRatioAndBlink()
    {
        DesktopPetWindow pet;
        pet.setPetSize(200);
        pet.show();
        pet.dockToEdge(DesktopPetWindow::DockEdge::Left);
        QCOMPARE(pet.size(), QSize(100, 200));
        // A fresh clip starts with 3400ms of open eyes. Later loops join the
        // 3520ms final open-eye pose to that first frame (6920ms between blinks).
        const QImage open = edgeFrame(QStringLiteral(":/desktop_pet/anim/peek-side-left.webp"), false);
        QTRY_VERIFY_WITH_TIMEOUT(sameDrawing(pet.currentSprite().toImage(),open), 2000);
        QElapsedTimer nextBlink;
        nextBlink.start();
        QTRY_VERIFY_WITH_TIMEOUT(!sameDrawing(pet.currentSprite().toImage(),open), 9000);
        QVERIFY(nextBlink.elapsed() > 3000);
        QTRY_VERIFY_WITH_TIMEOUT(sameDrawing(pet.currentSprite().toImage(),open), 2000);
        nextBlink.restart();
        QTRY_VERIFY_WITH_TIMEOUT(!sameDrawing(pet.currentSprite().toImage(),open), 9000);
        QVERIFY(nextBlink.elapsed() > 6000); // No rapid looping or constant blinking.
        QTRY_VERIFY_WITH_TIMEOUT(sameDrawing(pet.currentSprite().toImage(),open), 2000);
        QVERIFY(!pet.clipSettled());
        pet.hide();
    }

    void idleScheduleAlternatesWalksAndGestures()
    {
        DesktopPet::Animation animation;
        DesktopPet::IdleSchedule schedule(1234);
        QList<Action> actions;
        int gap = 0;
        for (int second = 0; second < 1200; ++second) {
            // Using the host keeps her awake, but must not starve autonomous behaviour.
            animation.noteInteraction();
            animation.advance(1);
            const auto next = schedule.advance(1, animation, false, true);
            ++gap;
            QVERIFY(gap <= 110);
            if (next != Action::Idle) {
                QVERIFY(gap >= 70);
                QVERIFY(next != Action::Cheer);
                actions.append(next);
                gap = 0;
            }
        }
        QVERIFY(actions.size() >= 10 && actions.size() <= 17);
        for (int i = 0; i < actions.size(); ++i) {
            const bool walk = actions[i] == Action::WalkLeft || actions[i] == Action::WalkRight;
            QCOMPARE(walk, i % 3 == 0);
        }
        DesktopPet::IdleSchedule stationary(1234);
        for (int second = 0; second < 300; ++second) {
            const auto next = stationary.advance(1, animation, false, false);
            QVERIFY(next != Action::WalkLeft && next != Action::WalkRight);
        }
        animation.setPlayback(1, true);
        for (int second = 0; second < 100; ++second)
            QCOMPARE(schedule.advance(1, animation, false, true), Action::Idle);
        animation.setPlayback(1, false);
        animation.advance(121);
        QCOMPARE(animation.action(), Action::Sleep);
        QCOMPARE(schedule.advance(100, animation, false, true), Action::Idle);
    }

    void pointerAttentionWaitsAndDoesNotRepeatedlyInterrupt()
    {
        DesktopPet::PointerAttention attention;
        QVERIFY(!attention.advance(0.4, true, true));
        QVERIFY(attention.advance(0.5, true, true));
        QVERIFY(!attention.advance(30, true, true)); // one greeting per visit
        QVERIFY(!attention.advance(0.1, false, true));
        QVERIFY(attention.advance(0.9, true, true));
        QVERIFY(!attention.advance(0.1, false, true));
        QVERIFY(!attention.advance(1, true, true)); // cooldown survives re-entry
        QVERIFY(!attention.advance(30, true, false)); // occupied, music or sleep
        QVERIFY(!attention.advance(0.4, true, true));
        QVERIFY(attention.advance(0.5, true, true));
    }

    void hostActivityStillAllowsAShortInwardWalkAndPointerGreeting()
    {
        DesktopPetWindow window;
        window.setPetSize(160);
        window.show();
        const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
        window.move(area.left() + 1, area.top() + 10);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(&window, &leave);
        QWidget hostSurface;
        QTimer activity;
        int moves = 0;
        connect(&activity, &QTimer::timeout, &hostSurface, [&] {
            const QPointF point(++moves, 1);
            QMouseEvent move(QEvent::MouseMove, point, point, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(&hostSurface, &move);
        });
        QElapsedTimer quiet;
        quiet.start();
        activity.start(100);
        // 70–110 eligible seconds plus a margin for the window timer.
        QTRY_VERIFY_WITH_TIMEOUT(window.walking(), 120000);
        QVERIFY2(quiet.elapsed() >= 68000, "Automatic walk interrupted quiet idle");
        QVERIFY(moves > 10);
        QCOMPARE(window.action(), Action::WalkRight); // choose the roomier side at the edge
        const int startX = window.x();
        QTest::qWait(200);
        QVERIFY(window.x() > startX);
        QVERIFY(area.contains(window.geometry()));
        QEnterEvent enter(window.rect().center(), window.rect().center(), window.geometry().center());
        QApplication::sendEvent(&window, &enter);
        QVERIFY(!window.walking());
        const QPoint resting = window.pos();
        QTRY_COMPARE_WITH_TIMEOUT(window.action(), Action::Nod, 2000);
        QVERIFY(window.stickerVisible());
        QCOMPARE(window.pos(), resting);
    }

    void autonomousWalkingYieldsToControlsAndCompanionSettingsPersist()
    {
        PetHost host;
        DesktopPetPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.startPlugin());
        DesktopPetWindow* pet = nullptr;
        for (auto* widget : QApplication::topLevelWidgets())
            if (auto* candidate = qobject_cast<DesktopPetWindow*>(widget)) pet = candidate;
        QVERIFY(pet);
        pet->setPetSize(160);
        const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
        pet->move(area.left() + 100, area.top() + 10);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(pet, &leave);
        pet->perform(Action::WalkRight, 6, false);
        QVERIFY(pet->walking());
        auto* walkBox = plugin.widget()->findChild<QCheckBox*>("petAutoWalk");
        auto* pointerBox = plugin.widget()->findChild<QCheckBox*>("petPointerInteraction");
        QVERIFY(walkBox); QVERIFY(pointerBox);
        QMenu menu;
        pet->buildMenu(menu);
        auto* walkAction = menu.findChild<QAction*>("petAutoWalk");
        auto* pointerAction = menu.findChild<QAction*>("petPointerInteraction");
        QVERIFY(walkAction); QVERIFY(pointerAction);
        walkAction->setChecked(false);
        QVERIFY(!pet->walking());
        QVERIFY(!walkBox->isChecked());
        pointerBox->setChecked(false);
        QVERIFY(!pointerAction->isChecked());
        QCOMPARE(host.config.get("DesktopPet/v1/autoWalk").toBool(), false);
        QCOMPARE(host.config.get("DesktopPet/v1/pointerInteraction").toBool(), false);

        // Disabling automatic walks does not remove the user's explicit walk action.
        pet->perform(Action::WalkRight);
        QVERIFY(pet->walking());
        pet->perform(Action::WalkRight, 6, false);
        pet->setPlayback(1, true, "test");
        QVERIFY(!pet->walking());
        QCOMPARE(pet->action(), Action::Dance);
        pet->setPlayback(1, false, {});
        pet->hideSticker();
        pet->perform(Action::WalkRight, 6, false);
        pet->chatPopup()->openNear(pet->geometry());
        QTRY_VERIFY_WITH_TIMEOUT(!pet->walking(), 1000);
        QVERIFY(plugin.stopPlugin());
        plugin.cleanup();
        QVERIFY(plugin.startPlugin());
        QVERIFY(!plugin.widget()->findChild<QCheckBox*>("petAutoWalk")->isChecked());
        QVERIFY(!plugin.widget()->findChild<QCheckBox*>("petPointerInteraction")->isChecked());
    }

    void autonomousGesturesVaryWithoutPreventingSleep()
    {
        DesktopPet::Animation animation;
        DesktopPet::IdleSchedule schedule(1234);
        QSet<int> seen;
        Action previous = Action::Idle;
        int beforeNap = 0;
        for (int second = 1; second <= 1200; ++second) {
            animation.advance(1);
            if (second == 120) QCOMPARE(animation.action(), Action::Sleep);
            if (second == 240) QCOMPARE(animation.action(), Action::Wake);
            const auto gesture = schedule.advance(1,animation,false);
            if (gesture != Action::Idle) {
                if (second < 120) ++beforeNap;
                QVERIFY(gesture != Action::Cheer);
                QVERIFY(gesture != previous);
                previous = gesture;
                seen.insert(int(gesture));
                animation.interact(gesture,6.4,false);
            }
        }
        QCOMPARE(beforeNap, 1);
        QVERIFY(seen.size() >= 4);
        QVERIFY(animation.action() != Action::Sleep);
        QCOMPARE(animation.idleSeconds(),1200.0);
        animation.interact(Action::Pet);
        QCOMPARE(animation.idleSeconds(),0.0);
        animation.advance(3);
        QCOMPARE(animation.action(),Action::Idle);
        animation.setPlayback(1,true);
        animation.setDanceEnabled(false);
        for (int i=0;i<100;++i) {
            animation.advance(1);
            QCOMPARE(schedule.advance(1,animation,false),Action::Idle);
        }
        animation.setPlayback(1,false);
        for (int i=0;i<100;++i) {
            animation.noteInteraction();
            animation.advance(1);
            QCOMPARE(schedule.advance(1,animation,true),Action::Idle);
        }
    }
    void edgePeeksUseCompactWindowsAndCanBeRecovered()
    {
        DesktopPetWindow window;
        window.setPetSize(200);
        window.show();
        const auto area = QGuiApplication::primaryScreen()->availableGeometry();
        const QString output = qEnvironmentVariable("QTMUSIC_PET_REVIEW_DIR");
        for (const auto edge : {DesktopPetWindow::DockEdge::Left,DesktopPetWindow::DockEdge::Right,
                                DesktopPetWindow::DockEdge::Bottom}) {
            window.move(area.center()-window.rect().center());
            const auto original = window.pos();
            window.dockToEdge(edge);
            QCOMPARE(window.dockedEdge(),edge);
            QVERIFY(area.contains(window.geometry()));
            QVERIFY(window.width() < window.petSize());
            if (edge == DesktopPetWindow::DockEdge::Left) QCOMPARE(window.x(),area.left());
            if (edge == DesktopPetWindow::DockEdge::Right) QCOMPARE(window.geometry().right(),area.right());
            if (edge == DesktopPetWindow::DockEdge::Bottom) {
                QCOMPARE(window.geometry().bottom(),area.bottom());
                QVERIFY(window.height() < window.petSize());
                QCOMPARE(window.currentSprite().size(),QSize(198,145));
            }
            const auto peekAction = window.action();
            window.setPlayback(80,true,"Music");
            QCOMPARE(window.action(),peekAction);
            window.keepOnScreen();
            window.hide(); window.show();
            QCOMPARE(window.action(),peekAction);
            if (!output.isEmpty()) {
                QDir().mkpath(output);
                QVERIFY(window.grab().save(output+QString("/edge-%1.png").arg(int(edge))));
            }
            QTest::mouseClick(&window,Qt::LeftButton,Qt::NoModifier,window.rect().center());
            QCOMPARE(window.dockedEdge(),DesktopPetWindow::DockEdge::None);
            QCOMPARE(window.size(),QSize(280,312));
            QCOMPARE(window.pos(),original);
            window.setPlayback(80,false,{});
        }
        window.hide();
    }
    void draggingToScreenEdgeDocksAndDraggingBackReleases()
    {
        DesktopPetWindow window;
        window.show();
        const auto area = QGuiApplication::primaryScreen()->availableGeometry();
        window.move(area.center()-window.rect().center());
        const auto center = window.rect().center();
        const auto from = window.mapToGlobal(center);
        const QPoint to(area.left()-60,from.y());
        QTest::mousePress(&window,Qt::LeftButton,Qt::NoModifier,center);
        QMouseEvent move(QEvent::MouseMove,QPointF(center+to-from),QPointF(to),
                         Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(&window,&move);
        QTest::mouseRelease(&window,Qt::LeftButton,Qt::NoModifier,window.rect().center());
        QCOMPARE(window.dockedEdge(),DesktopPetWindow::DockEdge::Left);
        QTest::mousePress(&window,Qt::LeftButton,Qt::NoModifier,window.rect().center());
        QCOMPARE(window.dockedEdge(),DesktopPetWindow::DockEdge::None);
        QTest::mouseRelease(&window,Qt::LeftButton);
        window.hide();
    }
    void musicInterruptsAutomaticGesture()
    {
        DesktopPetWindow window;
        window.show();
        window.perform(Action::Stretch,6.4,false);
        QCOMPARE(window.action(),Action::Stretch);
        window.setPlayback(8,true,"Music");
        QCOMPARE(window.action(),Action::Dance);
        window.hide();
    }
    void startupGreetingAppearsOnceWithoutFakeUserTurn()
    {
        FakePetChat runtime;
        runtime.greeting = {{"id","startup-test"},{"reply",QStringLiteral("小汐回来陪你啦～")},
                            {"emotion","happy"}};
        DesktopPetWindow window;
        auto* popup = window.chatPopup();
        QSignalSpy replies(popup,&PetChatPopup::replyArrived);
        popup->setAssistantCapabilityObject(&runtime);
        QCoreApplication::processEvents();
        QCOMPARE(replies.size(),0); // Respect an initially hidden pet.
        window.show();
        QTRY_COMPARE(replies.size(),1);
        auto* toast = popup->findChild<QWidget*>("petReplyToast");
        QVERIFY(toast && toast->isVisible());
        QVERIFY(toast->testAttribute(Qt::WA_ShowWithoutActivating));
        QCOMPARE(toast->findChild<QTextBrowser*>("petBubbleText")->toPlainText(),
                 runtime.greeting.value("reply").toString());
        QVERIFY(runtime.turns.isEmpty());
        popup->openNear(window.geometry());
        QVERIFY(!popup->findChild<QWidget*>("petUserBubble"));
        auto* conversation = popup->findChild<QScrollArea*>("petChatConversation");
        QCOMPARE(conversation->findChild<QTextBrowser*>("petBubbleText")->toPlainText(),
                 runtime.greeting.value("reply").toString());
        const QString output = qEnvironmentVariable("QTMUSIC_ASSISTANT_CHAT_REVIEW_DIR");
        if (!output.isEmpty()) {
            QDir().mkpath(output);
            QVERIFY(popup->grab().save(output + "/startup-chat.png"));
        }
        window.hide(); window.show();
        popup->setAssistantCapabilityObject(nullptr);
        popup->setAssistantCapabilityObject(&runtime); // Plugin reload in the same host.
        QCoreApplication::processEvents();
        QCOMPARE(replies.size(),1);
        popup->shutdown();
        FakePetChat restarted;
        restarted.greeting = {{"id","next-startup"},{"reply",QStringLiteral("又见面啦～")},
                              {"emotion","happy"}};
        popup->setAssistantCapabilityObject(&restarted);
        QTRY_COMPARE(replies.size(),2);
        QVERIFY(restarted.turns.isEmpty());
        popup->shutdown();
    }
    void longRepliesRemainReadable_data()
    {
        QTest::addColumn<int>("fontSize");
        QTest::newRow("normal") << 10;
        QTest::newRow("large") << 18;
    }
    void longRepliesRemainReadable()
    {
        QFETCH(int, fontSize);
        const QFont originalFont = QApplication::font();
        const auto restoreFont = qScopeGuard([originalFont] { QApplication::setFont(originalFont); });
        const QString originalStyle = qApp->styleSheet();
        const auto restoreStyle = qScopeGuard([originalStyle] { qApp->setStyleSheet(originalStyle); });
        // Match the host's generic input styling: message text must not inherit its padding.
        qApp->setStyleSheet(QStringLiteral(
            "QTextEdit { background: palette(base); border: 1px solid palette(mid); "
            "padding: 6px 10px; }"));
        QFont font = originalFont;
        font.setPointSize(fontSize);
        QApplication::setFont(font);
        FakePetChat runtime;
        DesktopPetWindow window;
        window.show();
        auto* popup = window.chatPopup();
        popup->setAssistantCapabilityObject(&runtime);
        const QString reply = QStringLiteral("小汐陪你慢慢听歌～这是完整的音乐介绍。\n").repeated(35)
            + QString(400, QLatin1Char('x')) + QStringLiteral("\n全文结束，晚安～");
        QVERIFY(runtime.sendMessage(QStringLiteral("想听你聊聊音乐")));
        runtime.complete(reply);
        auto* toast = popup->findChild<QWidget*>("petReplyToast");
        QVERIFY(toast);
        QVERIFY(toast->isVisible());
        auto* toastScroll = toast->findChild<QScrollArea*>("petReplyScroll");
        QVERIFY(toastScroll);
        QTRY_VERIFY(toastScroll->verticalScrollBar()->maximum() > 0);
        QVERIFY(toast->height() <= toast->screen()->availableGeometry().height());
        auto* toastText = toastScroll->findChild<QTextBrowser*>("petBubbleText");
        QVERIFY(toastText);
        QCOMPARE(toastText->document()->defaultFont().pointSize(), fontSize);
        QCOMPARE(toastText->toPlainText(), reply);
        QWheelEvent wheel(QPointF(20,20), toastText->viewport()->mapToGlobal(QPoint(20,20)),
                          QPoint(), QPoint(0,-120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(toastText->viewport(), &wheel);
        QTRY_VERIFY(toastScroll->verticalScrollBar()->value() > 0);
        toastScroll->verticalScrollBar()->setValue(toastScroll->verticalScrollBar()->maximum());
        QTextCursor end(toastText->document());
        end.movePosition(QTextCursor::End);
        QTRY_VERIFY(toastScroll->viewport()->rect().contains(
            toastText->viewport()->mapTo(toastScroll->viewport(), toastText->cursorRect(end).center())));
        const QString output = qEnvironmentVariable("QTMUSIC_ASSISTANT_CHAT_REVIEW_DIR");
        if (!output.isEmpty()) {
            QDir().mkpath(output);
            QVERIFY(toast->grab().save(output + QString("/long-toast-%1.png").arg(fontSize)));
        }
        toast->findChild<QPushButton*>("petReplyClose")->click();
        QVERIFY(!toast->isVisible());
        popup->openNear(window.geometry());
        auto* conversation = popup->findChild<QScrollArea*>("petChatConversation");
        auto* bubble = conversation->findChild<QWidget*>("petAssistantBubble");
        QVERIFY(bubble);
        auto* text = bubble->findChild<QTextBrowser*>("petBubbleText");
        QVERIFY(text);
        QCOMPARE(text->toPlainText(), reply);
        QTRY_VERIFY(conversation->verticalScrollBar()->maximum() > 0);
        QTRY_VERIFY(text->verticalScrollBar()->maximum() == 0);
        QCOMPARE(text->horizontalScrollBar()->maximum(), 0);
        QCOMPARE(text->viewport()->width(), text->width());
        // Even a 400-character uninterrupted identifier must fit the available line width.
        for (auto block = text->document()->begin(); block.isValid(); block = block.next())
            for (int i = 0; i < block.layout()->lineCount(); ++i)
                QVERIFY(block.layout()->lineAt(i).naturalTextWidth() <= text->viewport()->width() + 1);
        conversation->verticalScrollBar()->setValue(conversation->verticalScrollBar()->maximum());
        end = QTextCursor(text->document());
        end.movePosition(QTextCursor::End);
        QTRY_VERIFY(conversation->viewport()->rect().contains(
            text->viewport()->mapTo(conversation->viewport(), text->cursorRect(end).center())));
        if (!output.isEmpty())
            QVERIFY(popup->grab().save(output + QString("/long-chat-%1.png").arg(fontSize)));
        popup->shutdown();
    }
    void modelChatBubblesPersistAcrossClosingAndDoNotStealFocus()
    {
        FakePetChat runtime;
        DesktopPetWindow window;
        window.show();
        auto* popup=window.chatPopup();
        popup->setAssistantCapabilityObject(&runtime);
        popup->openNear(window.geometry());
        auto* input=popup->findChild<MusicLineEdit*>("petChatInput");
        input->setText(QStringLiteral("大肥鱼，今天想和你聊聊天"));
        popup->findChild<QPushButton*>("petChatSend")->click();
        QVERIFY(input->text().isEmpty());
        QSignalSpy replies(popup,&PetChatPopup::replyArrived);
        popup->close(); // Closing the editor allows the host to finish and deliver a toast.
        QCOMPARE(runtime.cancellations,0);
        runtime.complete(QStringLiteral("才不是大肥鱼呢！是陪你听歌的小鲸鱼～哼，今天有什么开心的事情呀？"),"angry");
        QCOMPARE(replies.count(),1);
        auto* toast=popup->findChild<QWidget*>("petReplyToast");
        QVERIFY(toast); QVERIFY(toast->isVisible());
        QVERIFY(toast->testAttribute(Qt::WA_ShowWithoutActivating));
        QVERIFY(toast->findChild<QLabel*>("petChatExpression"));
        QTRY_COMPARE(toast->findChild<QScrollArea*>("petReplyScroll")->verticalScrollBar()->maximum(), 0);
        popup->openNear(window.geometry());
        QVERIFY(!toast->isVisible());
        QVERIFY(popup->findChild<QWidget*>("petAssistantBubble"));
        const QString output=qEnvironmentVariable("QTMUSIC_ASSISTANT_CHAT_REVIEW_DIR");
        if (!output.isEmpty()) {
            QDir().mkpath(output); QCoreApplication::processEvents();
            QVERIFY(popup->grab().save(output+"/chat-conversation.png"));
            popup->close(); runtime.sendMessage(QStringLiteral("那就陪我轻轻摇摆一会儿～"));
            runtime.complete(QStringLiteral("好呀～跟着心里的拍子，慢慢晃一晃。今天就这样安静陪你一会儿。"),"happy");
            auto* secondToast=popup->findChild<QWidget*>("petReplyToast");
            QTRY_COMPARE(secondToast->findChild<QScrollArea*>("petReplyScroll")->verticalScrollBar()->maximum(), 0);
            QVERIFY(secondToast->grab().save(output+"/reply-bubble.png"));
        }
        popup->openNear(window.geometry());
        runtime.sendMessage(QStringLiteral("继续聊"));
        popup->shutdown(); QCOMPARE(runtime.cancellations,1);
    }
    void videoPhrasesReachHostAssistantUnchanged()
    {
        FakePetChat runtime;
        DesktopPetWindow window;
        auto* popup = window.chatPopup();
        popup->setAssistantCapabilityObject(&runtime);
        auto* input = popup->findChild<MusicLineEdit*>("petChatInput");
        auto* send = popup->findChild<QPushButton*>("petChatSend");
        QVERIFY(input && send);
        for (const auto& phrase : QStringList{QStringLiteral("打开本地视频"),
                 QStringLiteral("播放视频 https://example.test/mv.mp4"),
                 QStringLiteral("暂停视频"), QStringLiteral("继续视频"), QStringLiteral("停止视频")}) {
            input->setText(phrase);
            send->click();
            QVERIFY(input->text().isEmpty());
            QCOMPARE(runtime.turns.last().toObject().value("user").toString(), phrase);
            runtime.complete(QStringLiteral("已收到视频指令"));
        }
        popup->shutdown();
    }
    void initTestCase()
    {
        m_plugin.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        m_plugin.setFileName(QString::fromUtf8(QTMUSIC_DESKTOP_PET_PLUGIN_PATH));
        QVERIFY(!m_plugin.loadHints().testFlag(QLibrary::PreventUnloadHint));
        QVERIFY(!QFile::exists(QStringLiteral(":/desktop_pet/anim/dance-loop.webp")));
#ifdef Q_OS_WIN
        // Offscreen QPA has no Windows fallback font discovery. Load a CJK font
        // explicitly for the same Chinese strings used by the native host.
        const int id = QFontDatabase::addApplicationFont(
            QDir(qEnvironmentVariable("WINDIR")).filePath(QStringLiteral("Fonts/msyh.ttc")));
        if (id >= 0) QApplication::setFont(QFont(QFontDatabase::applicationFontFamilies(id).first(), 10));
#endif
    }

    void musicAndInteractionPriorities()
    {
        DesktopPet::Animation animation;
        animation.setPlayback(1, true);
        QCOMPARE(animation.action(), Action::Dance);
        animation.setAudio(1, .35, .7, .9, 1);
        animation.advance(.1);
        QVERIFY(animation.energy() > .5);
        animation.interact(Action::Feed, 2);
        QCOMPARE(animation.action(), Action::Feed);
        animation.setDragging(true);
        QCOMPARE(animation.action(), Action::Drag);
        animation.setDragging(false);
        QCOMPARE(animation.action(), Action::Protest);
        QVERIFY(DesktopPet::Animation::clipPlaysOnce(Action::Protest));
        QCOMPARE(DesktopPet::Animation::clipName(Action::Protest),QStringLiteral("protest"));
        animation.advance(3);
        QCOMPARE(animation.action(), Action::Dance);
        animation.setPlayback(1, false);
        QCOMPARE(animation.action(), Action::Idle);
        QCOMPARE(animation.energy(), 0.0);
        animation.advance(61);
        QCOMPARE(animation.action(), Action::Idle);
        animation.advance(DesktopPet::Animation::SleepAfterSeconds);
        QCOMPARE(animation.action(), Action::Sleep);
        animation.setPlayback(2, true);
        QCOMPARE(animation.action(), Action::Dance);
        animation.setDanceEnabled(false);
        QCOMPARE(animation.action(), Action::Idle);
    }

    void staleAudioAndSessionChanges()
    {
        DesktopPet::Animation animation;
        animation.setPlayback(10, true);
        animation.setAudio(9, 1, 1, 1, 1);
        QVERIFY(!animation.audioFresh());
        animation.setAudio(10, 1, 1, 1, 1);
        animation.advance(.1);
        QVERIFY(animation.energy() > .5);
        animation.advance(2);
        QVERIFY(!animation.audioFresh());
        QVERIFY(animation.energy() < .01);
        animation.setPlayback(11, true);
        QCOMPARE(animation.energy(), 0.0);
        animation.setAudio(11, std::numeric_limits<double>::quiet_NaN(), 0, 0, 0);
        animation.advance(.1);
        QCOMPARE(animation.energy(), 0.0);
    }

    void gentleSwayDoesNotAccelerateWithLoudness()
    {
        DesktopPet::Animation quiet, loud;
        quiet.setPlayback(1, true);
        loud.setPlayback(1, true);
        for (int i = 0; i < 100; ++i) {
            quiet.setAudio(1, .02, 0, 0, 0);
            loud.setAudio(1, 1, 1, 1, 1);
            quiet.advance(.01);
            loud.advance(.01);
            QCOMPARE(loud.phase(), quiet.phase());
            QCOMPARE(loud.frameIndex(), quiet.frameIndex());
        }
        // Less than one third of a sway after one second, even at full volume.
        QVERIFY(loud.phase() > 1.8 && loud.phase() < 1.9);
        QCOMPARE(loud.beatAccent(), 0.0); // Sustained signal cannot retrigger.
        loud.setAudio(1, 0, 0, 0, 0);
        loud.setAudio(1, 1, 1, 1, 1);
        loud.advance(.275);
        QVERIFY(loud.beatAccent() > .99);
        loud.setAudio(1, 0, 0, 0, 0);
        loud.setAudio(1, 1, 1, 1, 1); // Too close to the previous onset.
        loud.advance(.3);
        QCOMPARE(loud.beatAccent(), 0.0);
        loud.setPlayback(1, false);
        QCOMPARE(loud.beatAccent(), 0.0);
    }

    void idleBreathesQuietlyWithoutRocking()
    {
        DesktopPet::Animation animation;
        QCOMPARE(animation.action(), Action::Idle);
        double lowScaleY = 1e9, highScaleY = -1e9;
        double previous = animation.motion().scaleY;
        int blinking = 0;
        for (int step = 0; step < 1600; ++step) {
            animation.advance(0.01);
            const DesktopPet::Motion& motion = animation.motion();
            QCOMPARE(motion.lift, 0.0);
            QCOMPARE(motion.shear, 0.0);
            QCOMPARE(motion.rotateDeg, 0.0);
            QVERIFY(std::abs(motion.scaleX - 1.0) < 0.003);
            QVERIFY(std::abs(motion.scaleY - previous) < 0.00006);
            previous = motion.scaleY;
            if ((step + 1) % 500 == 0) QVERIFY(std::abs(motion.scaleY - 1.0) < 1e-6);
            if (animation.pose().to || animation.pose().from) ++blinking;
            lowScaleY = qMin(lowScaleY, motion.scaleY);
            highScaleY = qMax(highScaleY, motion.scaleY);
        }
        QVERIFY(blinking >= 23 && blinking <= 26);
        QVERIFY(highScaleY - lowScaleY > 0.005 && highScaleY - lowScaleY < 0.008);
    }

    void idleClipKeepsFeetPlantedAndBlinksOnce()
    {
        QFile manifest(QStringLiteral(":/desktop_pet/anim/manifest.json"));
        QVERIFY(manifest.open(QIODevice::ReadOnly));
        const auto timings = QJsonDocument::fromJson(manifest.readAll()).object()
            .value("resources").toObject().value("anim/idle.webp").toObject()
            .value("frameDelaysMs").toArray();
        QImageReader reader(QStringLiteral(":/desktop_pet/anim/idle.webp"));
        const QImage rest = reader.read().convertToFormat(QImage::Format_ARGB32);
        QCOMPARE(rest.size(), QSize(320, 320));
        int elapsedMs = reader.nextImageDelay();
        int blinkMs = 0;
        QCOMPARE(reader.imageCount(), 202);
        QCOMPARE(timings.size(), reader.imageCount());
        QCOMPARE(elapsedMs, timings.first().toInt());
        const QRect shoes(118,282,68,38);
        const QList<QRect> joints{{93,18,112,35},{74,92,22,28},{231,92,30,28},
                                  {98,206,21,24},{178,207,31,31},{242,215,46,54}};
        QList<bool> moved(joints.size(), false);
        for (int i = 1; i < reader.imageCount(); ++i) {
            const QImage frame = reader.read().convertToFormat(QImage::Format_ARGB32);
            QCOMPARE(frame.size(), rest.size());
            const int ms = reader.nextImageDelay();
            QCOMPARE(ms, timings.at(i).toInt());
            QVERIFY(ms >= 30 && ms <= 60);
            QVERIFY2(sameDrawing(rest.copy(shoes),frame.copy(shoes)), "Shoes shifted in the idle clip");
            const bool blinking = elapsedMs >= 8200;
            elapsedMs += ms;
            if (!blinking) {
                for (int j=0;j<joints.size();++j)
                    if (!moved[j]) moved[j] = !sameDrawing(rest.copy(joints[j]),frame.copy(joints[j]));
                continue;
            }
            blinkMs += ms;
            // Only the eyelids are moving at the end of the cycle.
            for (int y = 0; y < rest.height(); ++y) {
                const auto* a = reinterpret_cast<const QRgb*>(rest.constScanLine(y));
                const auto* b = reinterpret_cast<const QRgb*>(frame.constScanLine(y));
                for (int x = 0; x < rest.width(); ++x) {
                    if (qAlpha(a[x]) != qAlpha(b[x])) QFAIL("Idle silhouette moved during blink");
                    if (qAlpha(a[x]) && !(x >= 109 && x <= 188 && y >= 93 && y <= 125)
                            && a[x] != b[x]) QFAIL("Non-eye artwork changed during blink");
                }
            }
        }
        QCOMPARE(elapsedMs,8451);
        QCOMPARE(blinkMs,251);
        QVERIFY(!moved.contains(false));
        for (const QString stem : {QStringLiteral("welcome"), QStringLiteral("wake"),
                                   QStringLiteral("dance-end"), QStringLiteral("sit-return"),
                                   QStringLiteral("tumble-return"),QStringLiteral("protest")})
            QVERIFY(sameDrawing(rest, edgeFrame(QStringLiteral(":/desktop_pet/anim/%1.webp").arg(stem), true)));
        QVERIFY(sameDrawing(rest, edgeFrame(QStringLiteral(":/desktop_pet/anim/sleep-in.webp"), false)));
        QVERIFY(sameDrawing(rest, edgeFrame(QStringLiteral(":/desktop_pet/anim/sit-idle.webp"), false)));
    }

    void windowPlaysWholeIdleWithoutSkippingOrStalling()
    {
        DesktopPetWindow pet;
        pet.setPointerInteractionEnabled(false);
        pet.setAutoWalkEnabled(false);
        pet.show();
        QTRY_VERIFY(pet.findChild<QMovie*>(QStringLiteral("petClip-idle")));
        QPointer<QMovie> movie = pet.findChild<QMovie*>(QStringLiteral("petClip-idle"));
        QTRY_COMPARE(movie->state(), QMovie::Running);
        QCOMPARE(movie->speed(), 0); // the idle timer advances the decoder
        const int first = movie->currentFrameNumber();
        const int count = movie->frameCount();
        QCOMPARE(count, 202);
        QVERIFY(first >= 0);
        QSignalSpy changes(movie, &QMovie::frameChanged);
        // Drive the event loop normally. Polling with qWait can round every
        // ~42 ms movie timer up to the next polling interval on Windows.
        QEventLoop loop;
        QTimer limit;
        QElapsedTimer elapsed;
        qint64 lastFrameMs = 0;
        qint64 longestGapMs = 0;
        limit.setSingleShot(true);
        connect(&limit, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(movie, &QMovie::frameChanged, &loop, [&] {
            const auto now = elapsed.elapsed();
            longestGapMs = qMax(longestGapMs, now - lastFrameMs);
            lastFrameMs = now;
            if (changes.size() >= count) loop.quit();
        });
        elapsed.start();
        limit.start(15000);
        loop.exec();
        QVERIFY(limit.isActive());
        QCOMPARE(changes.size(), count);
        QVERIFY(elapsed.elapsed() > 7300);
        QVERIFY(longestGapMs < 500);
        QVERIFY(movie);
        for (int i = 0; i < count; ++i) QCOMPARE(changes[i][0].toInt(), (first + i + 1) % count);
        qInfo() << "Idle loop delivered" << count << "frames in" << lastFrameMs
                << "ms, longest interval" << longestGapMs << "ms";
        QTRY_VERIFY_WITH_TIMEOUT(changes.size() >= count + 3, 500);
        for (int i = 0; i < 3; ++i)
            QCOMPARE(changes[count + i][0].toInt(), (first + i + 1) % count);
        QCOMPARE(pet.action(), Action::Idle);
        pet.perform(Action::Pet);
        QCOMPARE(pet.action(), Action::Pet);
        QTRY_VERIFY(movie.isNull());
    }

    void poseBlendsBetweenAdjacentDrawings()
    {
        DesktopPet::Animation animation;
        animation.interact(Action::Pet, 4.0);
        const int frames = DesktopPet::Animation::frameCount(Action::Pet);
        double tightest = 1.0;
        for (int step = 0; step < 200; ++step) {
            animation.advance(0.005);
            const DesktopPet::Pose pose = animation.pose();
            QVERIFY(pose.blend >= 0.0 && pose.blend <= 1.0);
            QVERIFY(pose.from >= 0 && pose.from < frames);
            QVERIFY(pose.to >= 0 && pose.to < frames);
            tightest = qMin(tightest, pose.blend);
        }
        // A cross-fade weight below one half proves an in-between pose exists.
        QVERIFY(tightest < 0.5);
    }

    void allActionsHaveDistinctTransparentFrames()
    {
        for (const auto action : {Action::Idle, Action::Dance, Action::Pet, Action::Feed,
                                 Action::Play, Action::Drag, Action::Protest, Action::Sleep, Action::Wake, Action::Welcome}) {
            const QImage sheet(QStringLiteral(":/desktop_pet/%1.png").arg(DesktopPet::Animation::sheetName(action)));
            QVERIFY(!sheet.isNull());
            QVERIFY(sheet.hasAlphaChannel());
            QCOMPARE(sheet.width() % DesktopPet::Animation::frameCount(action), 0);
            const int width = sheet.width() / DesktopPet::Animation::frameCount(action);
            QVERIFY(width > 0);
            if (DesktopPet::Animation::frameCount(action) > 1)
                QVERIFY(sheet.copy(0, 0, width, sheet.height()) != sheet.copy(width, 0, width, sheet.height()));
        }
    }

    /// Guard for the AI-video asset pipeline. The clips are produced outside the
    /// repository, so nothing else in the build would notice a truncated file, a
    /// still-image export, or one that lost its alpha channel in transit. Every
    /// clip action must resolve to a real, multi-frame, 8-bit-alpha WebP.
    void clipActionsDecodeAsAnimatedAlphaWebp()
    {
        QList<Action> clipActions = {Action::Idle, Action::Welcome, Action::Protest, Action::Play, Action::Wake,
                                     Action::Dance, Action::DanceEnd, Action::Pet, Action::Feed,
                                     Action::Drag, Action::Sleep, Action::Sing,
                                     Action::WalkLeft, Action::WalkRight};
        // Every idle gesture is clip-only, so the same guard has to cover them:
        // they are produced outside the repository exactly like the ones above.
        for (const Action gesture : DesktopPet::allGestures()) clipActions << gesture;
        QStringList stems;
        for (const Action action : clipActions) {
            const QString stem = DesktopPet::Animation::clipName(action);
            QVERIFY2(!stem.isEmpty(), "clip action without a clip name");
            QVERIFY(DesktopPet::Animation::usesClip(action));
            stems << stem;
            const QString loopStem = DesktopPet::Animation::clipLoopName(action);
            if (!loopStem.isEmpty()) stems << loopStem;
            for (const QString& stage : {DesktopPet::Animation::clipEntryName(action),
                                        DesktopPet::Animation::clipReturnName(action)})
                if (!stage.isEmpty()) stems << stage;
            // A one-shot clip is the end of the thought: there is no tail to
            // hand over to, so claiming both would leave the window waiting for
            // a handover that never comes.
            if (DesktopPet::Animation::clipPlaysOnce(action))
                QVERIFY2(loopStem.isEmpty(), "a one-shot clip cannot also have a tail loop");
        }
        // Both halves of a split action are held to the same standard: the
        // entrance is played once and the tail clip is repeated, so a broken
        // tail would stall the pet on its last frame for hours.
        for (const QString& stem : stems) {
            const QString path = QStringLiteral(":/desktop_pet/anim/%1.webp").arg(stem);
            QImageReader reader(path);
            QVERIFY2(reader.canRead(), qPrintable(path));
            QVERIFY2(reader.supportsAnimation(), qPrintable(path));
            QVERIFY2(reader.imageCount() > 1, qPrintable(path));
            const QSize clipSize = reader.size();
            QVERIFY(clipSize.height() > 0);

            QImage previous;
            for (int frame = 0; frame < reader.imageCount(); ++frame) {
                const QImage raw = reader.read();
                QVERIFY2(!raw.isNull(), qPrintable(reader.errorString()));
                QCOMPARE(raw.size(), clipSize);
                QVERIFY(raw.hasAlphaChannel());
                const QImage image = raw.convertToFormat(QImage::Format_ARGB32);
                long transparent = 0, opaque = 0;
                for (int y = 0; y < image.height(); ++y) {
                    const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                    for (int x = 0; x < image.width(); ++x) {
                        const int alpha = qAlpha(line[x]);
                        if ((stem.endsWith(QStringLiteral("-return")) || stem == QStringLiteral("eat-entry")) &&
                            (x == 0 || y == 0 || x == image.width() - 1 || y == image.height() - 1))
                            QVERIFY2(alpha <= 16, qPrintable(stem + QStringLiteral(" clips the figure or leaks an adjacent cell")));
                        if (alpha == 0) ++transparent;
                        // Native generated RGBA art can use 254 for solid fills.
                        else if (alpha >= 250) ++opaque;
                    }
                }
                // Some of the canvas must be keyed out, and some of it must be
                // solid character - a frame that is all one or the other means
                // the chroma key or the export went wrong.
                QVERIFY2(transparent > 0, qPrintable(path));
                QVERIFY2(opaque > 0, qPrintable(path));
                if (frame > 0) QVERIFY2(image != previous, qPrintable(path));
                previous = image;
            }
        }
    }

    /// Animated WebP cannot be seeked, so playback is forwards-only and the loop
    /// is closed by hand. Walking past the last frame has to wrap rather than
    /// stop, otherwise a looping action would freeze on its final frame.
    void clipWrapsBackToTheStart()
    {
        QMovie movie(QStringLiteral(":/desktop_pet/anim/dance-loop.webp"), QByteArray("webp"));
        QVERIFY2(movie.isValid(), qPrintable(movie.lastErrorString()));
        QVERIFY(movie.jumpToFrame(0));
        const int frames = movie.frameCount();
        QVERIFY(frames > 1);
        const QImage first = movie.currentImage().convertToFormat(QImage::Format_ARGB32);
        QVERIFY(!first.isNull());
        QImage last;
        for (int step = 1; step <= frames; ++step) {
            QVERIFY2(movie.jumpToNextFrame(), "playback stalled before wrapping");
            last = movie.currentImage().convertToFormat(QImage::Format_ARGB32);
            QVERIFY(!last.isNull());
        }
        QCOMPARE(last, first);
    }

    /// The window has to actually draw the clip rather than the old spritesheet,
    /// and keep drawing new frames while the action is on screen.
    void windowDrawsAndAdvancesClipActions()
    {
        DesktopPetWindow window;
        window.setPetSize(200);
        window.show();
        window.perform(Action::Dance);
        QCOMPARE(window.action(), Action::Dance);
        QImageReader reader(QStringLiteral(":/desktop_pet/anim/dance-in.webp"));
        const QSize clipSize = reader.size();
        QTRY_COMPARE(window.currentSprite().size(), clipSize);
        const QImage first = window.currentSprite().toImage();
        QVERIFY(first.hasAlphaChannel());
        QTRY_VERIFY_WITH_TIMEOUT(window.currentSprite().toImage() != first, 3000);
        window.hide();
    }

    /// The idle gestures are registered as data, and this is what keeps that
    /// registration honest: each one has to resolve to a clip, none may fall back
    /// to a spritesheet, and none may claim a tail loop.
    ///
    /// Original full-body gestures park on their landing. Corrected side peeks
    /// use a newly authored blink loop with the same open-eye drawing at both ends.
    void idleGesturesResolveToPlayOnceClips()
    {
        const QList<Action> gestures = DesktopPet::allGestures();
        QCOMPARE(gestures.size(), 12);
        QSet<QString> stems;
        for (const Action gesture : gestures) {
            const QString stem = DesktopPet::Animation::clipName(gesture);
            QVERIFY2(!stem.isEmpty(), "a gesture without a clip");
            QVERIFY(DesktopPet::Animation::usesClip(gesture));
            QVERIFY2(DesktopPet::Animation::clipLoopName(gesture).isEmpty(),
                     qPrintable(QStringLiteral("%1 claimed a tail loop").arg(stem)));
            const bool sidePeek = gesture == Action::PeekSideLeft || gesture == Action::PeekSideRight;
            QCOMPARE(DesktopPet::Animation::clipPlaysOnce(gesture), !sidePeek);
            QVERIFY2(!stems.contains(stem), qPrintable(stem));
            stems.insert(stem);
        }
        // The other direction: the new switch arms must not have swallowed the
        // actions that were here first.
        QVERIFY(DesktopPet::Animation::clipPlaysOnce(Action::DanceEnd));
        QVERIFY(!DesktopPet::Animation::clipPlaysOnce(Action::Dance));
        QVERIFY(!DesktopPet::Animation::clipPlaysOnce(Action::Sleep));
        QVERIFY(!DesktopPet::Animation::clipPlaysOnce(Action::Sing));
        QCOMPARE(DesktopPet::Animation::clipName(Action::WalkLeft), QStringLiteral("walk-left"));
    }

    /// The window draws whatever canvas it is handed by scaling the canvas' long
    /// side to the pet size and standing it on the ground line. That makes the
    /// canvas' proportions the whole of her apparent size: a clip whose long side
    /// is the width renders her shorter than one whose long side is the height,
    /// at the same pet size, with nothing on screen to explain why.
    ///
    /// So the shared invariant is: height 320 for every clip, and the height is
    /// the long side. The second half is the figure's own share of the canvas --
    /// every clip normalises its own union bounding box onto one standing height,
    /// so this is also what catches a clip rebuilt from footage with a different
    /// camera distance.
    ///
    /// The share is measured over the **union of every frame**, not a sample from
    /// the middle. The middle is the wrong place to look: Act::Peek lies down and
    /// looks out from the bottom edge, so its middle frame is a head and two hands
    /// and fills 42% of its canvas -- legitimately, because she is prone. Reading
    /// that as a scale fault would have the test demanding she stand up during a
    /// lie-down. Measured across all 21 shipped clips the union share runs 0.83
    /// (the two side peeks, whose body is deliberately outside the frame) to 0.98.
    void clipCanvasesShareOneScale()
    {
        QList<Action> clipActions = {Action::Dance, Action::DanceEnd, Action::Pet, Action::Feed, Action::Protest,
                                     Action::Drag, Action::Sleep, Action::Sing,
                                     Action::WalkLeft, Action::WalkRight};
        for (const Action gesture : DesktopPet::allGestures()) clipActions << gesture;
        for (const Action action : clipActions) {
            const QString path = QStringLiteral(":/desktop_pet/anim/%1.webp")
                                     .arg(DesktopPet::Animation::clipName(action));
            QImageReader reader(path);
            QVERIFY2(reader.canRead(), qPrintable(path));
            const QSize size = reader.size();
            QVERIFY2(size.height() == 320,
                     qPrintable(QStringLiteral("%1 is %2px tall").arg(path).arg(size.height())));
            QVERIFY2(size.width() <= 320,
                     qPrintable(QStringLiteral("%1 is %2px wide -- the long side must be the "
                                               "height or the pet changes size between actions")
                                    .arg(path).arg(size.width())));
            int top = size.height(), bottom = -1;
            for (int frame = 0; frame < reader.imageCount(); ++frame) {
                const QImage raw = reader.read();
                QVERIFY(!raw.isNull());
                const QImage image = raw.convertToFormat(QImage::Format_ARGB32);
                for (int y = 0; y < image.height(); ++y) {
                    const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                    for (int x = 0; x < image.width(); ++x) {
                        if (qAlpha(line[x]) > 127) {
                            top = qMin(top, y);
                            bottom = qMax(bottom, y);
                            break;
                        }
                    }
                }
            }
            QVERIFY(bottom > top);
            const double share = double(bottom - top + 1) / double(size.height());
            QVERIFY2(share >= 0.80 && share <= 1.0,
                     qPrintable(QStringLiteral("%1: the figure fills %2%% of the canvas")
                                    .arg(path).arg(int(share * 100))));
        }
    }

    /// The two side peeks are one generated take and its mirror, which makes them
    /// the only pair that can be checked against each other. Two things have to
    /// survive the flip: the pair has to come out the same size, or the pet
    /// changes size when she turns round, and the visible body has to stay against
    /// the frame edge she is peeking round -- that edge is what gets aligned to
    /// the screen border when she is placed.
    void sidePeekPairMatchesAcrossTheFlip()
    {
        const QString leftPath = QStringLiteral(":/desktop_pet/anim/peek-side-left.webp");
        const QString rightPath = QStringLiteral(":/desktop_pet/anim/peek-side-right.webp");
        QImageReader left(leftPath), right(rightPath);
        QVERIFY2(left.canRead(), qPrintable(leftPath));
        QVERIFY2(right.canRead(), qPrintable(rightPath));
        QCOMPARE(left.imageCount(), right.imageCount());
        QCOMPARE(left.size().height(), right.size().height());
        // The two canvases come out of one crop rule applied to one take and its
        // mirror, so they have to agree to within a rounding step. This is the
        // assertion that caught the crop box clamping the left edge but not the
        // right: the mirror came out 4px wider, because the unclamped side kept
        // the 14 native px of padding that the clamped side had thrown away.
        QVERIFY2(qAbs(left.size().width() - right.size().width()) <= 2,
                 qPrintable(QStringLiteral("mirrored canvases drifted apart: %1 vs %2")
                                .arg(left.size().width()).arg(right.size().width())));
        // Read the shared edge out of the alpha rather than trusting the shot
        // sheet: the composition is the thing that has to be right, and it is the
        // one property that a re-run of the keyer could quietly destroy.
        //
        // Both clips are measured over the whole clip and **both sides** are
        // asserted -- the peeking side has to sit on its edge (that is the edge
        // that gets aligned to the screen border when she is placed), and the far
        // side has to keep some room, or the body is centred and she is not
        // peeking round anything at all.
        const auto edgeOverhang = [](const QString& path) {
            QImageReader reader(path);
            const QSize canvas = reader.size();
            int leftmost = canvas.width(), rightmost = -1;
            for (int frame = 0; frame < reader.imageCount(); ++frame) {
                const QImage raw = reader.read();
                if (raw.isNull()) continue;
                const QImage image = raw.convertToFormat(QImage::Format_ARGB32);
                for (int y = 0; y < image.height(); ++y) {
                    const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                    for (int x = 0; x < image.width(); ++x) {
                        if (qAlpha(line[x]) > 127) {
                            leftmost = qMin(leftmost, x);
                            rightmost = qMax(rightmost, x);
                        }
                    }
                }
            }
            return qMakePair(leftmost, canvas.width() - 1 - rightmost);
        };
        const QPair<int, int> l = edgeOverhang(leftPath);
        const QPair<int, int> r = edgeOverhang(rightPath);
        QVERIFY2(l.first <= 1, qPrintable(QStringLiteral("left peek is %1px off its edge").arg(l.first)));
        QVERIFY2(r.second <= 1, qPrintable(QStringLiteral("right peek is %1px off its edge").arg(r.second)));
        QVERIFY2(l.second >= 2,
                 qPrintable(QStringLiteral("left peek has only %1px behind her -- she is centred "
                                           "on her canvas, not peeking round an edge")
                                .arg(l.second)));
        QVERIFY2(r.first >= 2,
                 qPrintable(QStringLiteral("right peek has only %1px behind her -- she is centred "
                                           "on her canvas, not peeking round an edge")
                                .arg(r.first)));
    }

    /// A gesture has to actually play through in the window and stop on its own
    /// landing even when the requested hold is shorter than decoding playback.
    void recoveredActionPlaysEveryStage_data()
    {
        QTest::addColumn<int>("actionValue");
        QTest::newRow("meal") << int(Action::Feed);
        QTest::newRow("seated") << int(Action::SitIdle);
        QTest::newRow("tumble") << int(Action::Tumble);
    }

    void recoveredActionPlaysEveryStage()
    {
        QFETCH(int, actionValue);
        const auto action = Action(actionValue);
        DesktopPetWindow window;
        window.show();
        window.perform(action, 0.1);
        window.hideSticker();
        const QString review = qEnvironmentVariable("QTMUSIC_PET_RECOVERY_REVIEW_DIR");
        QTimer capture;
        int frame = 0;
        if (!review.isEmpty()) {
            const QString folder = review + QLatin1Char('/') + QTest::currentDataTag();
            QVERIFY(QDir().mkpath(folder));
            connect(&capture, &QTimer::timeout, &window, [&window, folder, &frame] {
                window.grab().save(folder + QStringLiteral("/%1.png").arg(frame++, 4, 10, QLatin1Char('0')));
            });
            capture.start(100);
        }
        QCOMPARE(window.clipInEntry(), action == Action::Feed);
        QVERIFY(!window.clipReturning());
        // Even a caller requesting 100 ms must not cut off the main action or recovery.
        QTRY_VERIFY_WITH_TIMEOUT(window.clipReturning(), 12000);
        QCOMPARE(window.action(), action);
        QVERIFY(!window.clipInEntry());
        QVERIFY(!window.clipSettled());
        QTRY_VERIFY_WITH_TIMEOUT(window.clipSettled(), 4000);
        QCOMPARE(window.action(), action);
        const QImage landing = edgeFrame(QStringLiteral(":/desktop_pet/anim/%1.webp")
            .arg(DesktopPet::Animation::clipReturnName(action)), true);
        QCOMPARE(landing.height(), 320);
        QVERIFY(landing.hasAlphaChannel());
        QVERIFY(sameDrawing(window.currentSprite().toImage(), landing));
        QTRY_COMPARE_WITH_TIMEOUT(window.action(), Action::Idle, 2000);
        QVERIFY(!window.clipReturning());
    }

    void recoveryCanBeReplayedAndInterrupted()
    {
        DesktopPetWindow window;
        window.show();
        window.perform(Action::Feed);
        QTRY_VERIFY_WITH_TIMEOUT(window.clipReturning(), 12000);
        window.perform(Action::Feed);
        QVERIFY(window.clipInEntry());
        QVERIFY(!window.clipReturning());
        QVERIFY(!window.clipSettled());
        window.perform(Action::Pet);
        QCOMPARE(window.action(), Action::Pet);
        QVERIFY(!window.clipInEntry());
        QVERIFY(!window.clipReturning());
        // A cancelled preparation's queued callback must not resume the old meal.
        QTest::qWait(1200);
        QCOMPARE(window.action(), Action::Pet);
        QVERIFY(!window.clipReturning());
        window.perform(Action::Feed);
        window.dockToEdge(DesktopPetWindow::DockEdge::Bottom);
        QVERIFY(!window.clipInEntry());
        QVERIFY(!window.clipReturning());
        QCOMPARE(window.dockedEdge(), DesktopPetWindow::DockEdge::Bottom);
        window.undock();
        window.perform(Action::Feed);
        QVERIFY(window.clipInEntry());
        window.hide();
        QVERIFY(!window.clipInEntry());
        QVERIFY(!window.clipReturning());
        for (QMovie* movie : window.findChildren<QMovie*>())
            QVERIFY(movie->state() != QMovie::Running);
    }

    void gesturePlaysThroughAndParksOnItsLanding()
    {
        DesktopPetWindow window;
        window.show();
        window.perform(Action::Stretch, 0.1);
        QCOMPARE(window.action(), Action::Stretch);
        QVERIFY(!window.clipSettled());
        const QImage landing = edgeFrame(QStringLiteral(":/desktop_pet/anim/stretch.webp"), true);
        QVERIFY(!landing.isNull());
        QTRY_VERIFY_WITH_TIMEOUT(window.clipSettled(), 12000);
        QCOMPARE(window.action(), Action::Stretch);
        QVERIFY2(sameDrawing(window.currentSprite().toImage(), landing),
                 "the clip stopped somewhere other than its last drawing");
        QTRY_COMPARE_WITH_TIMEOUT(window.action(), Action::Idle, 2000);
        window.hide();
    }

    /// Sleep settles: the entrance shows her dozing off and is played once, then
    /// the tail is repeated. Replaying the entrance would wake her up on every
    /// pass, which is exactly what the split exists to prevent.
    void sleepPlaysTheEntranceOnceThenRepeatsTheTail()
    {
        DesktopPetWindow window;
        window.show();
        window.perform(Action::Sleep);
        QCOMPARE(window.action(), Action::Sleep);
        QVERIFY(!window.clipInTailLoop());
        QElapsedTimer handover;
        handover.start();
        QTRY_VERIFY_WITH_TIMEOUT(window.clipInTailLoop(), 8000);
        // The entrance is 2.4 s. A handover well past that means the entrance
        // clip is looping instead of playing once, which only happens when its
        // loop count is infinite and `finished()` never fires.
        QVERIFY2(handover.elapsed() < 4500, qPrintable(QString::number(handover.elapsed())));
        // An action with no tail clip must never claim to be in the tail.
        window.perform(Action::Sing);
        QCOMPARE(window.action(), Action::Sing);
        QTest::qWait(400);
        QVERIFY(!window.clipInTailLoop());
        window.hide();
    }

    /// Dance is split for the same reason Sleep is, only the stakes are higher:
    /// the user watched it loop and saw the pop. The entrance runs once, and
    /// then the repeat takes over for as long as the music does.
    void dancePlaysTheEntranceOnceThenLoopsForever()
    {
        DesktopPetWindow window;
        window.show();
        window.perform(Action::Dance);
        QCOMPARE(window.action(), Action::Dance);
        QVERIFY(!window.clipInTailLoop());
        QElapsedTimer handover;
        handover.start();
        QTRY_VERIFY_WITH_TIMEOUT(window.clipInTailLoop(), 6000);
        // The entrance is 1.21 s. Landing well past that means it is looping
        // instead of playing once -- which is what an infinite loop count on the
        // entrance file does, since `finished()` never fires for those.
        QVERIFY2(handover.elapsed() < 2500, qPrintable(QString::number(handover.elapsed())));
        window.hide();
    }

    /// Stopping the music while she is dancing is answered by movement rather
    /// than by a mood sticker: the two would be the same event said twice.
    void pauseIsAnsweredByTheWindDownNotByASticker()
    {
        DesktopPetWindow window;
        window.show();
        window.setPlayback(1, true, QStringLiteral("一首歌"));
        QCOMPARE(window.action(), Action::Dance);
        // The resume pops the "乐" sticker. Waiting it out keeps the question
        // "did the pause raise a sticker" unambiguous.
        QTest::qWait(StickerPopup::kTotalMs + 100);
        QVERIFY(!window.stickerVisible());
        // By now the entrance has handed over, so the wind-down cuts in from the
        // loop rather than from the opening -- the case the seam was scored for.
        QVERIFY(window.clipInTailLoop());

        window.setPlayback(1, false, QStringLiteral("一首歌"));
        QCOMPARE(window.action(), Action::DanceEnd);
        QVERIFY2(!window.stickerVisible(), "the wind-down is the reaction; a sticker says it twice");

        // With dancing switched off there is no dance to wind down from, so the
        // pause keeps the mood it always had.
        window.setDanceEnabled(false);
        QTRY_VERIFY_WITH_TIMEOUT(window.action() != Action::DanceEnd, 9000);
        window.setPlayback(1, true, QStringLiteral("一首歌"));
        QTest::qWait(StickerPopup::kTotalMs + 100);
        window.setPlayback(1, false, QStringLiteral("一首歌"));
        QVERIFY(window.stickerVisible());

        // And a pause is only a dance ending if she was dancing. Being
        // interrupted mid-pat is not a wind-down she has any reason to do.
        window.setDanceEnabled(true);
        window.setPlayback(1, true, QStringLiteral("一首歌"));
        QTest::qWait(StickerPopup::kTotalMs + 100);
        window.perform(Action::Pet);
        QCOMPARE(window.action(), Action::Pet);
        window.hideSticker();
        window.setPlayback(1, false, QStringLiteral("一首歌"));
        QCOMPARE(window.action(), Action::Pet);
        QVERIFY2(window.stickerVisible(), "a pause outside the dance keeps the mood reaction");
        window.hide();
    }

    /// The wind-down is its own take: she walks out of the dance and stops on a
    /// standing pose with her arms down and her eyes open. Playing it once and
    /// parking on that landing is the whole design -- repeating it would read as
    /// dancing again, and rewinding would snap her back into the move she is
    /// supposed to be leaving.
    ///
    /// Two things have to hold, and they are checked separately because they fail
    /// for different reasons. This one is that the clip arrives somewhere: the
    /// drawing it stops on is the landing, not the dance it started from.
    void windDownParksOnItsLanding()
    {
        DesktopPetWindow window;
        window.show();
        window.perform(Action::DanceEnd);
        QCOMPARE(window.action(), Action::DanceEnd);

        // Read the clip's own frames rather than trusting a hand-picked pose: the
        // last one is the landing, the first one is the dance.
        QList<QImage> frames;
        {
            QImageReader reader(QStringLiteral(":/desktop_pet/anim/dance-end.webp"));
            QVERIFY2(reader.canRead(), qPrintable(reader.errorString()));
            for (int frame = 0; frame < reader.imageCount(); ++frame) {
                const QImage raw = reader.read().convertToFormat(QImage::Format_ARGB32);
                QVERIFY(!raw.isNull());
                frames << raw;
            }
        }
        QVERIFY(frames.size() > 1);
        const QImage last = frames.constLast();
        const QImage first = frames.constFirst();
        QVERIFY(first != last);

        // The clip runs 3.38 s of frames but 3.9 s of wall clock -- QMovie plays an
        // animated WebP at about 48 ms a frame rather than the 42 ms the frame rate
        // implies, because Qt's frame timer rounds up to the system timer tick. So
        // a fixed sleep would race the landing. Wait on the state instead:
        // "settled" is exactly the moment the landing is on screen.
        //
        // Reaching this point at all is itself the check that the pause reaction
        // is held for long enough. The hold is 4.5 s against 3.9 s of playback, so
        // if either number moves the wrong way the action hands back before the
        // clip lands, `clipSettled` never turns true, and this times out.
        QTRY_VERIFY_WITH_TIMEOUT(window.clipSettled(), 8000);
        QCOMPARE(window.action(), Action::DanceEnd);
        const QImage parked = window.currentSprite().toImage();
        QVERIFY(!parked.isNull());
        QVERIFY2(sameDrawing(parked, last),
                 qPrintable(QStringLiteral("parked %1x%2 is not the landing frame")
                                .arg(parked.width()).arg(parked.height())));
        QVERIFY2(!sameDrawing(parked, first),
                 "the clip rewound to its first drawing instead of parking on the landing");
        window.hide();
    }

    /// The other half: parked means parked. A one-shot clip is stopped by a flag
    /// rather than by the movie itself, so a bug there shows up as the clip being
    /// started again on the next tick -- from its first drawing, every 30 ms,
    /// which reads as a stutter on the landing.
    ///
    /// The reaction is asked to hold far longer than it does in production here.
    /// Wedging this into the production hold would mean sampling a state that
    /// lives 0.6 s, and a loaded machine can spend that on the frames in between;
    /// the hold's own adequacy is what the test above is for.
    void windDownStaysParkedOnItsLanding()
    {
        DesktopPetWindow window;
        window.show();
        window.perform(Action::DanceEnd, 20.0);
        QCOMPARE(window.action(), Action::DanceEnd);

        const QImage landing = edgeFrame(QStringLiteral(":/desktop_pet/anim/dance-end.webp"), true);
        QVERIFY(!landing.isNull());
        QTRY_VERIFY_WITH_TIMEOUT(window.clipSettled(), 8000);
        QVERIFY2(sameDrawing(window.currentSprite().toImage(), landing),
                 "the landing is not on screen the moment the clip stops");

        // Ten ticks later nothing has moved underneath it. The action is held for
        // far longer than the clip, so this cannot race the hand-back.
        QTest::qWait(300);
        QVERIFY2(sameDrawing(window.currentSprite().toImage(), landing),
                 "a one-shot clip must not be started again once it has finished");
        QVERIFY2(window.clipSettled(), "the parked state was dropped while the landing was showing");
        window.hide();
    }

    /// The landing must not be the drawing the entrance starts from. The first
    /// wind-down was the entrance reversed, so its last drawing *was* the
    /// entrance's first -- which made the wipe-out park her on the generation
    /// seed: a waving pose with her eyes shut, arms never coming down. Reusing the
    /// entrance is exactly the thing that has to stay fixed.
    ///
    /// Nothing else in the pipeline can see this. The reversed clip cut in
    /// perfectly and every seam number was the best of the candidates; the take
    /// was simply in the wrong state when it stopped. So the check is the one
    /// property that is both objective and specific to the mistake: the two clips
    /// must not share a drawing. How well the landing *reads* is a judgement, and
    /// that one stays in the review artifacts where a human can make it.
    void windDownDoesNotLandOnTheEntrance()
    {
        const QImage landing = edgeFrame(QStringLiteral(":/desktop_pet/anim/dance-end.webp"), true);
        const QImage opening = edgeFrame(QStringLiteral(":/desktop_pet/anim/dance-in.webp"), false);
        const QImage rest = edgeFrame(QStringLiteral(":/desktop_pet/anim/idle.webp"), false);
        QVERIFY(!rest.isNull());
        QVERIFY2(sameDrawing(landing, rest), "landing must settle on the first resting pose");
        QVERIFY(!landing.isNull());
        QVERIFY(!opening.isNull());
        QVERIFY2(!sameDrawing(landing, opening),
                 "the wind-down ends on the drawing the entrance starts with, so it is the "
                 "entrance reused rather than a settle of its own");
    }

    /// The walk clips animate in place, so on their own the pet just treadmills.
    /// The window travels with the action now, in the direction the clip faces.
    void walkingCarriesTheWindowInTheDirectionOfTravel()
    {
        DesktopPetWindow window;
        window.setPetSize(160);
        window.show();
        const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
        QVERIFY2(area.width() > window.width() + 200, "desktop too narrow to test a walk");

        QVERIFY(!window.walking());
        // Middle of the screen, so there is room to travel both ways.
        window.move(area.center().x(), area.top() + 10);

        window.perform(Action::WalkRight);
        QCOMPARE(window.action(), Action::WalkRight);
        QVERIFY(window.walking());
        const int startX = window.x();
        QTest::qWait(300);
        QVERIFY2(window.x() > startX,
                 qPrintable(QStringLiteral("right walk x %1 -> %2").arg(startX).arg(window.x())));

        window.perform(Action::WalkLeft);
        QCOMPARE(window.action(), Action::WalkLeft);
        QVERIFY(window.walking());
        const int turnX = window.x();
        QTest::qWait(300);
        QVERIFY2(window.x() < turnX,
                 qPrintable(QStringLiteral("left walk x %1 -> %2").arg(turnX).arg(window.x())));

        // Picking her up ends the walk: the drag action outranks it.
        const QPoint center = window.rect().center();
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, center);
        QTest::mouseMove(&window, center - QPoint(40, 30));
        QCOMPARE(window.action(), Action::Drag);
        QVERIFY(!window.walking());
        const int heldX = window.x();
        QTest::qWait(200);
        QCOMPARE(window.x(), heldX);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, center);
        window.hide();
    }

    /// Running out of desktop ends the walk instead of leaving her running at
    /// the wall, and the resting position is announced once rather than on every
    /// tick -- the listener writes it to the settings file.
    void walkStopsAtTheDesktopEdge()
    {
        DesktopPetWindow window;
        window.setPetSize(160);
        window.show();
        const QRect area = QGuiApplication::primaryScreen()->availableGeometry();

        const int edgeX = area.right() - window.width() + 1;
        window.move(edgeX, area.top() + 10);
        QCOMPARE(window.x(), edgeX);

        QSignalSpy placements(&window, &DesktopPetWindow::placementChanged);
        window.perform(Action::WalkRight);
        QCOMPARE(window.action(), Action::WalkRight);
        QTest::qWait(250);
        QVERIFY2(!window.walking(), "walk must end when the desktop does");
        QCOMPARE(window.x(), edgeX);
        QCOMPARE(window.action(), Action::Idle);
        QTest::qWait(150);
        QCOMPARE(placements.count(), 1);
        window.hide();
    }

    void windowInputVisibilityAndGifFallback()
    {
        DesktopPetWindow window;
        window.show();
        QVERIFY(window.animationRunning());
        const auto idle = window.currentSprite().toImage();
        QVERIFY(!idle.isNull());
        QString error;
        QVERIFY(!window.loadDanceClip(QStringLiteral("/missing/pet.gif"), &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(window.currentSprite().toImage(), idle);
        window.move(-10000, -10000);
        window.keepOnScreen();
        QVERIFY(QGuiApplication::primaryScreen()->availableGeometry().contains(window.geometry()));
        QSignalSpy commands(&window, &DesktopPetWindow::playbackCommand);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, window.rect().center());
        QTRY_COMPARE(window.action(), Action::Pet);
        QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, window.rect().center());
        QCOMPARE(commands.count(), 0);
        QVERIFY(window.chatPopup()->isVisible());
        auto* input = window.chatPopup()->findChild<MusicLineEdit*>(QStringLiteral("petChatInput"));
        QVERIFY(input);
        QTRY_VERIFY(input->hasFocus());
        window.hide();
        QVERIFY(!window.chatPopup()->isVisible());
        QVERIFY(!window.animationRunning());
    }

    void chatInputRetainsDraftAndRespectsChineseComposition()
    {
        DesktopPetWindow window;
        window.show();
        QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, window.rect().center());
        auto* popup = window.chatPopup();
        auto* input = popup->findChild<MusicLineEdit*>(QStringLiteral("petChatInput"));
        auto* feedback = popup->findChild<QLabel*>(QStringLiteral("petChatFeedback"));
        QVERIFY(input);
        QTRY_VERIFY(input->hasFocus());
        QSignalSpy submits(input, &MusicLineEdit::submissionRequested);
        input->setText(QStringLiteral(" "));
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(submits.count(), 0);
        input->clear();
        QInputMethodEvent composition(QStringLiteral("nihao"), {});
        QApplication::sendEvent(input, &composition);
        QTest::keyClick(input, Qt::Key_Return);
        QTest::keyClick(input, Qt::Key_Escape);
        QCOMPARE(submits.count(), 0);
        QVERIFY(popup->isVisible());
        QInputMethodEvent commit;
        commit.setCommitString(QStringLiteral("你好，小鲸鱼"));
        QApplication::sendEvent(input, &commit);
        QCOMPARE(input->text(), QStringLiteral("你好，小鲸鱼"));
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(submits.count(), 1);
        QVERIFY(feedback->text().contains(QStringLiteral("尚未发送")));
        QCOMPARE(input->text(), QStringLiteral("你好，小鲸鱼"));
        QTest::keyClick(input, Qt::Key_Escape);
        QVERIFY(!popup->isVisible());
        QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, window.rect().center());
        QCOMPARE(window.chatPopup(), popup);
        QCOMPARE(input->text(), QStringLiteral("你好，小鲸鱼"));
        QTRY_VERIFY(input->hasFocus());
        input->setText(QStringLiteral("/status"));
        popup->findChild<QPushButton*>(QStringLiteral("petChatSend"))->click();
        QVERIFY(feedback->text().contains(QStringLiteral("未提供音乐命令通道")));
        QCOMPARE(input->text(), QStringLiteral("/status"));
    }

    void chatReadsHostFeedbackAndClosesOwnerOnHide()
    {
        int statusReads = 0;
        MusicCommandRuntime runtime([&] {
            ++statusReads;
            return QJsonObject{{QStringLiteral("state"), QStringLiteral("paused")},
                               {QStringLiteral("title"), QStringLiteral("真实歌曲")}};
        });
        DesktopPetWindow window;
        window.setChatCapabilityObject(&runtime);
        window.show();
        auto* popup = window.chatPopup();
        auto* input = popup->findChild<MusicLineEdit*>(QStringLiteral("petChatInput"));
        auto* feedback = popup->findChild<QLabel*>(QStringLiteral("petChatFeedback"));
        QSignalSpy playback(&window, &DesktopPetWindow::playbackCommand);
        popup->openNear(window.geometry());
        input->setText(QStringLiteral("/status"));
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(input->text().isEmpty());
        QTRY_VERIFY(feedback->text().contains(QStringLiteral("真实歌曲")));
        QCOMPARE(statusReads, 1);
        QCOMPARE(playback.count(), 0);
        input->setText(QStringLiteral("/status"));
        QTest::keyClick(input, Qt::Key_Return);
        window.hide();
        QCoreApplication::processEvents();
        QVERIFY(!popup->isVisible());
        QCOMPARE(statusReads, 1); // Hiding closes the pending request before execution.
        window.show();
        popup->openNear(window.geometry());
        input->setText(QStringLiteral("/status"));
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_COMPARE(statusReads, 2); // Reopening uses a fresh owner, not a closed one.
        QMenu menu;
        window.buildMenu(menu);
        for (auto* action : menu.actions())
            if (action->text() == QStringLiteral("播放 / 暂停")) action->trigger();
        QCOMPARE(playback.count(), 1); // Right-click playback remains available.
    }

    void pluginLifecycleSettingsAndLateEvents()
    {
        PetHost host;
        DesktopPetPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        QVERIFY(plugin.startPlugin());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicPlaybackSnapshot), 1);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        auto* page = plugin.widget();
        auto* visible = page->findChild<QCheckBox*>(QStringLiteral("petVisible"));
        QVERIFY(visible);
        visible->setChecked(false);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        QCOMPARE(host.config.get(QStringLiteral("DesktopPet/v1/visible")).toBool(), false);
        page->findChild<QPushButton*>(QStringLiteral("petResetPosition"))->click();
        QVERIFY(visible->isChecked());
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 1);
        auto* dance = page->findChild<QCheckBox*>(QStringLiteral("petDance"));
        dance->setChecked(false);
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        host.events.publish(PluginEvents::MusicPlaybackSnapshot,
            {{QStringLiteral("playing"), true}, {QStringLiteral("sessionId"), 3},
             {QStringLiteral("title"), QStringLiteral("<b>song</b>")}}, IBaseEventBus::PublishMode::Async);
        QVERIFY(plugin.stopPlugin());
        QCoreApplication::processEvents();
        QCOMPARE(host.events.subscriberCount(PluginEvents::MusicPlaybackSnapshot), 0);
        QCOMPARE(host.config.get(QStringLiteral("DesktopPet/v1/visible")).toBool(), true);
        QPointer<QWidget> pageGuard = page;
        plugin.cleanup();
        QVERIFY(pageGuard.isNull());
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        QCOMPARE(plugin.widget()->findChild<QCheckBox*>(QStringLiteral("petDance"))->isChecked(), false);
        QVERIFY(plugin.widget()->findChild<QCheckBox*>(QStringLiteral("petVisible"))->isChecked());
    }

    void voiceSwitchPersistsAndMatchesContextMenu()
    {
        PetHost host; host.config.set(QStringLiteral("DeepSeekVoice/v1/autoRead"), false);
        PetVoiceEvents events;
        host.events.subscribe(PluginEvents::AssistantVoiceConfigure, {&events, SLOT(onEvent(QString,QVariantMap))});
        DesktopPetPlugin plugin; plugin.setCore(&host); QVERIFY(plugin.startPlugin());
        auto* box = plugin.widget()->findChild<QCheckBox*>(QStringLiteral("petVoiceEnabled"));
        QVERIFY(box); QVERIFY(!box->isChecked());
        DesktopPetWindow* pet = nullptr;
        for (auto* widget : QApplication::topLevelWidgets())
            if (auto* candidate = qobject_cast<DesktopPetWindow*>(widget)) pet = candidate;
        QVERIFY(pet);
        QMenu menu; pet->buildMenu(menu);
        auto* action = menu.findChild<QAction*>(QStringLiteral("petVoiceEnabled"));
        QVERIFY(action); QVERIFY(action->isCheckable()); QVERIFY(!action->isChecked());
        action->setChecked(true); QVERIFY(box->isChecked()); QVERIFY(pet->voiceEnabled());
        QVERIFY(host.config.get(QStringLiteral("DeepSeekVoice/v1/autoRead")).toBool());
        box->setChecked(false); QVERIFY(!action->isChecked()); QVERIFY(!pet->voiceEnabled());
        QVERIFY(!host.config.get(QStringLiteral("DeepSeekVoice/v1/autoRead")).toBool());
        const int beforeQuery = events.configured.size();
        host.events.publish(PluginEvents::AssistantVoiceSettingsQuery, {}, IBaseEventBus::PublishMode::Sync);
        QCOMPARE(events.configured.size(), beforeQuery + 1);
        QVERIFY(events.configured.last().value("active").toBool());
        QVERIFY(!events.configured.last().value("enabled").toBool());
        QVERIFY(plugin.stopPlugin()); QVERIFY(!events.configured.last().value("active").toBool());
        QCOMPARE(host.events.subscriberCount(PluginEvents::AssistantVoiceSettingsQuery), 0);
        plugin.cleanup();
        BasicConfigManager restored; QVERIFY(restored.load(host.directory.filePath(QStringLiteral("plugin.ini"))));
        QVERIFY(!restored.get(QStringLiteral("DeepSeekVoice/v1/autoRead"), true).toBool());
        QVERIFY(plugin.startPlugin());
        QVERIFY(!plugin.widget()->findChild<QCheckBox*>(QStringLiteral("petVoiceEnabled"))->isChecked());
    }

#ifdef QTMUSIC_VOICE_PLUGIN_PATH
    void voiceAssistantUsesPetSwitchForEitherPluginStartOrder_data()
    {
        QTest::addColumn<bool>("voiceFirst");
        QTest::newRow("voice-first") << true;
        QTest::newRow("pet-first") << false;
    }
    void voiceAssistantUsesPetSwitchForEitherPluginStartOrder()
    {
        QFETCH(bool, voiceFirst);
        PetHost host; FakePetChat chat; host.assistant = &chat;
        PetVoiceEvents events;
        host.events.subscribe(PluginEvents::AssistantVoiceSpeak, {&events, SLOT(onEvent(QString,QVariantMap))});
        host.events.subscribe(PluginEvents::AssistantVoiceCancel, {&events, SLOT(onEvent(QString,QVariantMap))});
        QPluginLoader loader;
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(QStringLiteral(QTMUSIC_VOICE_PLUGIN_PATH));
        auto* object = loader.instance(); QVERIFY2(object, qPrintable(loader.errorString()));
        auto* voice = qobject_cast<IBasePlugin*>(object);
        auto* lifecycle = qobject_cast<IPluginLifecycleParticipant*>(object);
        QVERIFY(voice && lifecycle); voice->setCore(&host);
        DesktopPetPlugin pet; pet.setCore(&host);
        const auto cleanup = qScopeGuard([&] { pet.stopPlugin(); voice->cleanup(); loader.unload(); });
        if (voiceFirst) QVERIFY(voice->startPlugin());
        QVERIFY(pet.startPlugin());
        if (!voiceFirst) QVERIFY(voice->startPlugin());
        auto* box = pet.widget()->findChild<QCheckBox*>(QStringLiteral("petVoiceEnabled")); QVERIFY(box);
        QVERIFY(chat.sendMessage("first")); chat.complete("first reply"); QCOMPARE(events.spoken.size(), 1);
        const int beforeStop = events.cancelled.size();
        box->setChecked(false); QVERIFY(events.cancelled.size() > beforeStop);
        QCOMPARE(lifecycle->pendingOperationCount(), 0);
        QVERIFY(chat.sendMessage("silent")); chat.complete("silent reply"); QCOMPARE(events.spoken.size(), 1);
        box->setChecked(true); QCOMPARE(events.spoken.size(), 1);
        QVERIFY(chat.sendMessage("next")); chat.complete("next reply"); QCOMPARE(events.spoken.size(), 2);
        QVERIFY(pet.stopPlugin()); QCOMPARE(lifecycle->pendingOperationCount(), 0);
        QVERIFY(host.config.get(QStringLiteral("DeepSeekVoice/v1/autoRead")).toBool());
        QVERIFY(chat.sendMessage("pet stopped")); chat.complete("stopped reply"); QCOMPARE(events.spoken.size(), 2);
        QVERIFY(pet.startPlugin()); QCOMPARE(events.spoken.size(), 2);
        QVERIFY(chat.sendMessage("pet back")); chat.complete("back reply"); QCOMPARE(events.spoken.size(), 3);
    }
#endif

    void shoesMeetShadowAtEverySupportedScale()
    {
        DesktopPetWindow pet;
        pet.setPointerInteractionEnabled(false);
        pet.setAutoWalkEnabled(false);
        pet.show();
        const QString output = qEnvironmentVariable("QTMUSIC_PET_REVIEW_DIR");
        if (!output.isEmpty()) QVERIFY(QDir().mkpath(output));
        for (const int size : {120,160,200,220,240,280,320,360}) {
            pet.setPetSize(size);
            QTest::qWait(60);
            const QImage image = pet.grab().toImage().convertToFormat(QImage::Format_ARGB32);
            if (!output.isEmpty()) QVERIFY(image.save(output + QStringLiteral("/feet-%1.png").arg(size)));
            const qreal ratio = image.devicePixelRatio();
            const int mid = image.width()/2;
            const int reach = qRound(size*0.16*ratio);
            // Locate the shoes from opaque ink, independently of the sprite's
            // transparent margins. A translucent contact patch must already
            // be underneath each shoe at the next scanline.
            for (int foot=0;foot<2;++foot) {
                const int start = mid + (foot ? 0 : -reach);
                int sole=-1, contact=-1;
                for (int y=image.height()-2; y>image.height()/2 && sole<0; --y) {
                    for (int x=start;x<start+reach;++x) {
                        if(qAlpha(image.pixel(x,y))>200) { sole=y; contact=x; break; }
                    }
                }
                QVERIFY(sole>0);
                int alpha=qAlpha(image.pixel(contact,sole+1));
                QVERIFY2(alpha>12, qPrintable(QStringLiteral("Shoe gap at size %1, foot %2").arg(size).arg(foot)));
                QVERIFY(qAlpha(image.pixel(mid,image.height()-1))==0);
            }
        }
    }

    void dropShowsOneProtestAndReturnsToMusic()
    {
        DesktopPetWindow pet;
        pet.setPetSize(220);
        pet.show();
        pet.move(QGuiApplication::primaryScreen()->availableGeometry().center()-pet.rect().center());
        pet.setPlayback(87,true,"demo");
        const QPoint center=pet.rect().center();
        const auto drag=[&] {
            QTest::mousePress(&pet,Qt::LeftButton,Qt::NoModifier,center);
            QTest::mouseMove(&pet,center+QPoint(32,-21));
        };
        drag();
        QCOMPARE(pet.action(),Action::Drag);
        QVERIFY(!pet.stickerVisible());
        QVERIFY(pet.findChild<QMovie*>(QStringLiteral("petClip-drag")));
        QTest::mouseRelease(&pet,Qt::LeftButton,Qt::NoModifier,center);
        QCOMPARE(pet.action(),Action::Protest);
        QVERIFY(pet.stickerVisible());
        auto* reactionSticker = pet.findChild<QWidget*>("desktopPetSticker");
        QVERIFY(reactionSticker && reactionSticker->isVisible());
        QCOMPARE(reactionSticker->property("expression").toString(), QStringLiteral("angry"));
        auto *reaction=pet.findChild<QMovie*>(QStringLiteral("petClip-protest"));
        QVERIFY(reaction);
        QCOMPARE(reaction->currentFrameNumber(),0);
        QVERIFY(sameDrawing(pet.currentSprite().toImage(),edgeFrame(QStringLiteral(":/desktop_pet/anim/protest.webp"),false)));
        QSignalSpy poses(reaction,&QMovie::frameChanged);
        const int frames=reaction->frameCount();
        QTRY_VERIFY_WITH_TIMEOUT(pet.clipSettled(),5000);
        QCOMPARE(pet.action(),Action::Protest);
        QCOMPARE(poses.size(),frames-1);
        for(int i=0;i<poses.size();++i) QCOMPARE(poses[i][0].toInt(),i+1);
        QTRY_COMPARE_WITH_TIMEOUT(pet.action(),Action::Dance,1800);
        pet.setPlayback(87,false,{});
        drag();
        QCOMPARE(pet.action(),Action::Drag);
        pet.hide();
        pet.show();
        QCOMPARE(pet.action(),Action::Idle);
    }

    void dragDoesNotClickAndSizeIsClamped()
    {
        DesktopPetWindow window;
        window.show();
        const QPoint original = window.pos();
        const QPoint center = window.rect().center();
        QSignalSpy commands(&window, &DesktopPetWindow::playbackCommand);
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, center);
        QTest::mouseMove(&window, center - QPoint(40, 30));
        QCOMPARE(window.action(), Action::Drag);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, center);
        QVERIFY(window.pos() != original);
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        QCOMPARE(window.action(), Action::Protest);
        QVERIFY(window.stickerVisible());
        QVERIFY(window.currentMessage().isEmpty());
        QCOMPARE(commands.count(), 0);
        window.setPetSize(10000);
        QCOMPARE(window.petSize(), 360);
        window.setPetSize(-100);
        QCOMPARE(window.petSize(), 120);
    }

    void customGifLoadsAndInvalidReplacementPreservesIt()
    {
        QTemporaryDir directory;
        QFile file(directory.filePath(QStringLiteral("dance.gif")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        // Two transparent 1x1 GIF frames; a decoder fixture, not production artwork.
        const QByteArray gif = QByteArray::fromBase64("R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7");
        const int frameStart = gif.indexOf(QByteArray::fromHex("21f9"));
        QVERIFY(frameStart > 0);
        file.write(gif.left(gif.size() - 1));
        file.write(gif.mid(frameStart, gif.size() - frameStart - 1));
        file.write(";"); file.close();
        DesktopPetWindow window;
        window.show();
        QVERIFY(window.loadDanceClip(file.fileName()));
        window.setPlayback(7, true, QStringLiteral("Test"));
        QTRY_COMPARE(window.currentSprite().size(), QSize(1, 1));
        QCOMPARE(window.findChild<QMovie*>(QStringLiteral("petDanceMovie"))->speed(), 75);
        QVERIFY(!window.loadDanceClip(directory.filePath(QStringLiteral("missing.gif"))));
        QCOMPARE(window.currentSprite().size(), QSize(1, 1));
        window.setPlayback(7, false, {});
        QVERIFY(window.currentSprite().width() > 1);
        window.loadDanceClip({});
        window.setPlayback(7, true, {});
        QVERIFY(window.currentSprite().width() > 1);
    }

    void allActionsUseContinuousMotion()
    {
        // Every active action has a continuous timeline. Sheets are decoder fallbacks.
        for (const QString stem : {QStringLiteral("pet"), QStringLiteral("eat"),
                                    QStringLiteral("cheer"), QStringLiteral("dance-loop"),
                                    QStringLiteral("sit-idle"), QStringLiteral("tumble")}) {
            QImageReader reader(QStringLiteral(":/desktop_pet/anim/%1.webp").arg(stem));
            QVERIFY2(reader.imageCount() >= 48, qPrintable(stem));
            int videoRateFrames = 0;
            for (int i = 0; i < reader.imageCount(); ++i) {
                QVERIFY2(!reader.read().isNull(), qPrintable(stem));
                const int delay = reader.nextImageDelay();
                // Earlier quality cleanup holds a few clear dance frames twice.
                QVERIFY2(delay > 0 && delay <= 84, qPrintable(stem));
                if (delay <= 50) ++videoRateFrames;
            }
            QVERIFY2(videoRateFrames * 4 >= reader.imageCount() * 3, qPrintable(stem));
        }
        for (const Action action : {Action::Idle, Action::Play, Action::Wake, Action::Welcome})
            QVERIFY(DesktopPet::Animation::usesClip(action));
    }

    void interruptedActionsKeepOpaqueArtwork()
    {
        DesktopPetWindow window;
        window.setPointerInteractionEnabled(false);
        window.setAutoWalkEnabled(false);
        window.setPetSize(200);
        window.show();
        QTest::qWait(80);
        // Interrupt two gestures midway before watching longer reactions.
        // The character must remain solid and visible through each change.
        int index = 0;
        for (const auto action : {Action::Pet, Action::Dance, Action::Feed, Action::Nod, Action::Cheer}) {
            window.perform(action);
            window.hideSticker();
            const int frames = ++index <= 2 ? 5 : 12;
            for (int frame = 0; frame < frames; ++frame) {
                const QImage image = window.grab().toImage().convertToFormat(QImage::Format_ARGB32);
                const qreal pixelScale = image.devicePixelRatio();
                int opaque = 0, blue = 0;
                for (int y = 0; y < image.height(); ++y) {
                    const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                    for (int x = 0; x < image.width(); ++x) {
                        if (qAlpha(row[x]) < 230) continue;
                        ++opaque;
                        if (qBlue(row[x]) > qRed(row[x]) + 35) ++blue;
                    }
                }
                QVERIFY(opaque > 10000 * pixelScale * pixelScale);
                QVERIFY(blue > 3500 * pixelScale * pixelScale);
                QTest::qWait(16);
            }
        }
    }

    void touchVideoPlaysOnceAndReturnsWithoutTruncation()
    {
        QVERIFY(DesktopPet::Animation::clipPlaysOnce(Action::Pet));
        QImageReader reader(QStringLiteral(":/desktop_pet/anim/pet.webp"));
        QCOMPARE(reader.imageCount(), 97);
        QCOMPARE(reader.size(), QSize(320, 320));
        QImage first, last;
        int duration = 0;
        for (int index = 0; index < reader.imageCount(); ++index) {
            last = reader.read();
            QVERIFY(!last.isNull());
            if (!index) first = last;
            duration += reader.nextImageDelay();
        }
        QCOMPARE(duration, 3233);
        QVERIFY(sameDrawing(first, last));

        DesktopPetWindow window;
        window.setPointerInteractionEnabled(false);
        window.setAutoWalkEnabled(false);
        window.show();
        QElapsedTimer elapsed;
        elapsed.start();
        window.perform(Action::Pet);
        window.hideSticker();
        QCOMPARE(window.action(), Action::Pet);
        auto* movie = window.findChild<QMovie*>(QStringLiteral("petClip-pet"));
        QVERIFY(movie);
        QList<int> presented{movie->currentFrameNumber()};
        connect(movie, &QMovie::frameChanged, &window, [&](int frame) { presented.append(frame); });
        QTRY_VERIFY_WITH_TIMEOUT(window.clipSettled(), 10000);
        const auto elapsedMs = elapsed.elapsed();
        QCOMPARE(window.action(), Action::Pet);
        QVERIFY(sameDrawing(window.currentSprite().toImage(), last));
        QCOMPARE(presented.first(), 0);
        QCOMPARE(presented.last(), 96);
        for (int index = 1; index < presented.size(); ++index)
            QVERIFY(presented[index] >= presented[index - 1]);
        QCOMPARE(presented.size(), 97);
        qInfo() << "Touch video: presented" << presented.size() << "frames; wall time to last frame" << elapsedMs << "ms";
        QTRY_COMPARE_WITH_TIMEOUT(window.action(), Action::Idle, 3000);
        window.perform(Action::Pet);
        QVERIFY(!window.clipSettled());
        QVERIFY(sameDrawing(window.currentSprite().toImage(), first));
        window.hide();
    }

    void bundledArtworkMatchesMotionManifest()
    {
        QFile manifest(QStringLiteral(":/desktop_pet/anim/manifest.json"));
        QVERIFY(manifest.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(manifest.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("style")).toString(),
                 QStringLiteral("grounded-idle-v6"));
        const QJsonObject resources = root.value(QStringLiteral("resources")).toObject();
        QVERIFY(!resources.isEmpty());
        QCOMPARE(resources.size(), 50);
        int movies = 0;
        for (const auto& resource : resources) {
            QVERIFY(resource.toObject().value("source").toString().startsWith("assets/tide/"));
            const auto info = resource.toObject();
            if (!info.contains("frames")) continue;
            const int fps = info.value("fps").toInt();
            QVERIFY(fps == 24 || fps == 30);
            QVERIFY(info.value("duration").toInt() >= qRound(info.value("frames").toInt() * 1000.0 / fps) - 1);
            ++movies;
        }
        QCOMPARE(movies, 35);
        QDirIterator it(QStringLiteral(":/desktop_pet"), QDir::Files, QDirIterator::Subdirectories);
        int checked = 0;
        while (it.hasNext()) {
            const QString path = it.next();
            if (!path.endsWith(QStringLiteral(".png")) && !path.endsWith(QStringLiteral(".gif"))
                && !path.endsWith(QStringLiteral(".webp"))) continue;
            const QString alias = path.mid(QStringLiteral(":/desktop_pet/").size());
            QVERIFY2(resources.contains(alias), qPrintable(path));
            QFile asset(path);
            QVERIFY(asset.open(QIODevice::ReadOnly));
            const QString digest = QString::fromLatin1(
                QCryptographicHash::hash(asset.readAll(), QCryptographicHash::Sha256).toHex());
            QCOMPARE(digest, resources.value(alias).toObject().value(QStringLiteral("sha256")).toString());
            ++checked;
        }
        QCOMPARE(checked, resources.size());
    }

    void generatedDancePresetsDecodeAndPersist()
    {
        PetHost host;
        DesktopPetPlugin plugin;
        plugin.setCore(&host);
        QVERIFY(plugin.initialize());
        QVERIFY(plugin.startPlugin());
        for (const QString key : {QStringLiteral("side-step"), QStringLiteral("hand-wave")}) {
            const QString path = QStringLiteral(":/desktop_pet/dance-%1.webp").arg(key);
            QImageReader reader(path);
            QCOMPARE(reader.imageCount(), 90);
            QImage previous;
            int duration = 0;
            for (int frame = 0; frame < reader.imageCount(); ++frame) {
                const QImage image = reader.read();
                QVERIFY2(!image.isNull(), qPrintable(reader.errorString()));
                QCOMPARE(image.size(), QSize(320, 320));
                QVERIFY(image.hasAlphaChannel());
                QCOMPARE(image.pixelColor(0, 0).alpha(), 0);
                QVERIFY(previous.isNull() || image != previous);
                duration += reader.nextImageDelay();
                previous = image;
            }
            QCOMPARE(duration, 3000);
            auto* button = plugin.widget()->findChild<QPushButton*>(QStringLiteral("petDancePreset-%1").arg(key));
            QVERIFY(button);
            button->click();
            QCOMPARE(host.config.get(QStringLiteral("DesktopPet/v1/danceGif")).toString(), path);
            plugin.stopPlugin();
            plugin.cleanup();
            QVERIFY(plugin.initialize());
            QVERIFY(plugin.startPlugin());
            QVERIFY(plugin.widget()->findChild<QLabel*>(QStringLiteral("petDanceLabel"))->text().contains(QStringLiteral("舒缓循环")));
            DesktopPetWindow window;
            window.show();
            QVERIFY(window.loadDanceClip(path));
            window.setPlayback(1, true, {});
            QCOMPARE(window.currentSprite().size(), QSize(320, 320));
            QCOMPARE(window.findChild<QMovie*>(QStringLiteral("petDanceMovie"))->speed(), 100);
        }
        plugin.widget()->findChild<QPushButton*>(QStringLiteral("petDefaultDance"))->click();
        QVERIFY(host.config.get(QStringLiteral("DesktopPet/v1/danceGif")).toString().isEmpty());
    }

    void dynamicPluginActuallyUnloads()
    {
        int statusReads = 0;
        MusicCommandRuntime runtime([&] {
            ++statusReads;
            return QJsonObject{{QStringLiteral("state"), QStringLiteral("paused")},
                               {QStringLiteral("title"), QStringLiteral("宿主真实状态")}};
        });
        PetHost host;
        host.commands = &runtime;
        for (int cycle = 0; cycle < 2; ++cycle) {
            auto* instance = m_plugin.instance();
            QVERIFY2(instance, qPrintable(m_plugin.errorString()));
            const QString dance = QStringLiteral(":/desktop_pet/anim/dance-loop.webp");
            QVERIFY(QFile::exists(dance));
            auto* plugin = qobject_cast<IBasePlugin*>(instance);
            QVERIFY(plugin);
            plugin->setCore(&host);
            QVERIFY(plugin->initialize());
            QVERIFY(plugin->startPlugin());
            QPointer<QObject> guard = instance;
            QWidget* pet = nullptr;
            for (auto* window : QApplication::topLevelWidgets())
                if (window->objectName() == QStringLiteral("desktopPetWindow")) pet = window;
            QVERIFY(pet);
            QTest::mouseDClick(pet, Qt::LeftButton, Qt::NoModifier, pet->rect().center());
            QPointer<QWidget> chat = pet->findChild<QWidget*>(QStringLiteral("petChatPopup"));
            QVERIFY(chat && chat->isVisible());
            auto* input = chat->findChild<QLineEdit*>(QStringLiteral("petChatInput"));
            auto* feedback = chat->findChild<QLabel*>(QStringLiteral("petChatFeedback"));
            QVERIFY(input && feedback);
            input->setText(QStringLiteral("/status"));
            QTest::keyClick(input, Qt::Key_Return);
            QTRY_VERIFY(feedback->text().contains(QStringLiteral("宿主真实状态")));
            QCOMPARE(statusReads, cycle + 1);
            plugin->stopPlugin(); plugin->cleanup();
            QVERIFY(chat.isNull());
            QVERIFY2(m_plugin.unload(), qPrintable(m_plugin.errorString()));
            QVERIFY(guard.isNull());
            QVERIFY(!QFile::exists(dance));
            QCOMPARE(host.events.subscriberCount(PluginEvents::MusicAudioFrame), 0);
        }
    }

    void hostPlaybackControlsDanceInLoadedPlugin()
    {
        PetHost host;
        const QString dance = QStringLiteral(":/desktop_pet/dance-hand-wave.gif");
        host.config.setMultiple({
            {QStringLiteral("DesktopPet/v1/visible"), true},
            {QStringLiteral("DesktopPet/v1/dance"), true},
            {QStringLiteral("DesktopPet/v1/danceGif"), dance}});
        auto* plugin = qobject_cast<IBasePlugin*>(m_plugin.instance());
        QVERIFY2(plugin, qPrintable(m_plugin.errorString()));
        plugin->setCore(&host);
        QVERIFY(plugin->initialize());
        QVERIFY(plugin->startPlugin());
        QWidget* pet = nullptr;
        for (auto* window : QApplication::topLevelWidgets()) {
            if (window->objectName() == QStringLiteral("desktopPetWindow")) pet = window;
        }
        QVERIFY(pet);
        QVERIFY(pet->isVisible());
        auto* movie = pet->findChild<QMovie*>(QStringLiteral("petDanceMovie"));
        QVERIFY(movie);
        // A persisted GIF preference migrates to the same dance in the new set.
        QCOMPARE(movie->fileName(), QStringLiteral(":/desktop_pet/dance-hand-wave.webp"));
        QCOMPARE(movie->state(), QMovie::NotRunning);
        QSignalSpy frames(movie, &QMovie::frameChanged);
        host.events.publish(PluginEvents::MusicPlaybackSnapshot,
            {{QStringLiteral("playing"), true}, {QStringLiteral("sessionId"), 42},
             {QStringLiteral("title"), QStringLiteral("Playback integration")}},
            IBaseEventBus::PublishMode::Async);
        QTRY_COMPARE(movie->state(), QMovie::Running);
        QCOMPARE(movie->speed(), 100);
        QTRY_VERIFY(frames.count() >= 2);
        // The host returns to Playing after seek buffering or a new track.
        // The loaded DLL must restart its movie without a manual play toggle.
        for (quint64 session : {quint64(42), quint64(43), quint64(44)}) {
            host.events.publish(PluginEvents::MusicPlaybackSnapshot,
                {{QStringLiteral("playing"), false},
                 {QStringLiteral("sessionId"), QVariant::fromValue(session)}});
            QTRY_VERIFY(movie->state() != QMovie::Running);
            const int before = frames.count();
            host.events.publish(PluginEvents::MusicPlaybackSnapshot,
                {{QStringLiteral("playing"), true},
                 {QStringLiteral("sessionId"), QVariant::fromValue(session)}});
            QTRY_COMPARE(movie->state(), QMovie::Running);
            QTRY_VERIFY(frames.count() > before);
        }
        host.events.publish(PluginEvents::MusicPlaybackSnapshot,
            {{QStringLiteral("playing"), false}, {QStringLiteral("sessionId"), 42}},
            IBaseEventBus::PublishMode::Async);
        QTRY_COMPARE(movie->state(), QMovie::NotRunning);
        plugin->stopPlugin();
        plugin->cleanup();
        QVERIFY2(m_plugin.unload(), qPrintable(m_plugin.errorString()));
    }

    /// Every mood in the enum needs art behind it. A missing resource cannot be
    /// caught by the compiler, and a sticker that silently does nothing looks
    /// exactly like a pet that ignored the click.
    ///
    /// The green-leak count is the part that ties this to the asset pipeline: the
    /// character has no green anywhere in its palette, so a green-dominant opaque
    /// pixel can only be chroma that survived keying. The keyer's despill clamp
    /// is supposed to make that impossible.
    void everyStickerIsBundledAsAlphaArtWithoutChromaLeak()
    {
        const auto stickers = DesktopPet::allStickers();
        QCOMPARE(stickers.size(), 6);
        QSet<QString> names;
        QSet<QString> labels;
        for (const auto sticker : stickers) {
            const QString name = DesktopPet::stickerName(sticker);
            const QString label = DesktopPet::stickerLabel(sticker);
            QVERIFY(!name.isEmpty());
            QVERIFY(!label.isEmpty());
            names.insert(name);
            labels.insert(label);

            const QPixmap art(QStringLiteral(":/desktop_pet/stickers/%1.png").arg(name));
            QVERIFY2(!art.isNull(), qPrintable(QStringLiteral("missing sticker %1").arg(name)));
            const QImage image = art.toImage().convertToFormat(QImage::Format_ARGB32);
            QVERIFY(image.hasAlphaChannel());
            QCOMPARE(image.size(), QSize(512, 512));

            int opaque = 0;
            int greenLeak = 0;
            int transparent = 0;
            for (int y = 0; y < image.height(); ++y) {
                const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                for (int x = 0; x < image.width(); ++x) {
                    const QRgb pixel = line[x];
                    if (qAlpha(pixel) < 8) { ++transparent; continue; }
                    if (qAlpha(pixel) < 250) continue;
                    ++opaque;
                    if (int(qGreen(pixel))
                        - qMax(int(qRed(pixel)), int(qBlue(pixel))) > 60) ++greenLeak;
                }
            }
            QVERIFY2(greenLeak == 0, qPrintable(QStringLiteral("%1: %2 green pixels survived "
                                                              "keying").arg(name).arg(greenLeak)));
            // A head-and-shoulders bust in a 512 square: not a sliver, and not a
            // filled square either.
            QVERIFY2(opaque > image.width() * image.height() / 10, qPrintable(name));
            QVERIFY2(opaque < image.width() * image.height() * 4 / 5, qPrintable(name));
            QVERIFY(transparent > image.width() * image.height() / 10);
        }
        QCOMPARE(names.size(), stickers.size());
        QCOMPARE(labels.size(), stickers.size());
    }

    /// The pop-up is a top-level window of its own, so none of this can be
    /// checked by looking at what the pet paints.
    void stickerPopRisesLandsHoldsAndTakesItselfAway()
    {
        StickerPopup popup;
        QVERIFY(!popup.active());
        const QPixmap art(QStringLiteral(":/desktop_pet/stickers/happy.png"));
        QVERIFY(!art.isNull());

        const QRect desktop = QGuiApplication::primaryScreen()->availableGeometry();
        QVERIFY2(desktop.width() > 400 && desktop.height() > 400, "desktop too small");
        const QPoint anchor = desktop.center();
        popup.showSticker(art, 200, anchor);
        QVERIFY(popup.active());
        QVERIFY(popup.isVisible());
        QCOMPARE(popup.size(), QSize(200, 200));
        // Without this the sticker becomes a dead zone over the pet and over
        // whatever else it covers.
        QVERIFY(popup.testAttribute(Qt::WA_TransparentForMouseEvents));
        QVERIFY(popup.testAttribute(Qt::WA_TranslucentBackground));
        // Centred on the anchor, sitting on top of it.
        QCOMPARE(popup.geometry().bottom() + 1, anchor.y());
        QVERIFY(qAbs(popup.geometry().center().x() - anchor.x()) <= 1);

        // Starts small and near-invisible, so it reads as arriving.
        QVERIFY(popup.stickerScale() < 0.7);
        QVERIFY(popup.stickerOpacity() < 0.5);

        QTest::qWait(int((StickerPopup::kPopSeconds + StickerPopup::kSettleSeconds) * 1000) + 60);
        QCOMPARE(popup.stickerScale(), 1.0);
        QCOMPARE(popup.stickerOpacity(), 1.0);

        // Flat through the hold: this is the part that would flicker.
        QTest::qWait(400);
        QCOMPARE(popup.stickerOpacity(), 1.0);
        QVERIFY(popup.active());

        // And it leaves on its own, with nobody asking it to.
        QTRY_VERIFY_WITH_TIMEOUT(!popup.active(), StickerPopup::kTotalMs + 900);
        QVERIFY(!popup.isVisible());

        // Asking for another one while it is up restarts it rather than stacking.
        popup.showSticker(art, 200, anchor);
        QVERIFY(popup.active());
        popup.hideSticker();
        QVERIFY(!popup.active());
        QVERIFY(!popup.isVisible());
    }

    void manualActionsUseOnePortraitAndKeepItBesideThePet()
    {
        DesktopPetWindow pet;
        pet.setPetSize(200);
        const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
        pet.move(area.topLeft() + QPoint(4, 4));
        pet.show();
        auto* popup = pet.findChild<StickerPopup*>("desktopPetSticker");
        QVERIFY(popup && popup->windowFlags().testFlag(Qt::WindowTransparentForInput));
        const QList<QPair<Action, Sticker>> expected = {
            {Action::Pet, Sticker::Happy}, {Action::Feed, Sticker::Joy},
            {Action::Play, Sticker::Surprised}, {Action::Dance, Sticker::Joy},
            {Action::Sing, Sticker::Happy}, {Action::Nod, Sticker::Happy},
            {Action::Peek, Sticker::Surprised}, {Action::Stretch, Sticker::Happy},
            {Action::SitIdle, Sticker::Happy}, {Action::Cheer, Sticker::Joy},
            {Action::Yawn, Sticker::Sad}, {Action::Think, Sticker::Surprised},
            {Action::Stomp, Sticker::Angry}, {Action::Tumble, Sticker::Cry},
            {Action::Startled, Sticker::Surprised}, {Action::Sleep, Sticker::Sad},
            {Action::Wake, Sticker::Surprised}, {Action::WalkLeft, Sticker::Happy},
            {Action::WalkRight, Sticker::Happy}
        };
        for (const auto& [action, mood] : expected) {
            pet.perform(action);
            QVERIFY(popup->isVisible());
            QCOMPARE(popup->property("expression").toString(), DesktopPet::stickerName(mood));
            QCOMPARE(popup->accessibleName(), DesktopPet::stickerLabel(mood));
            QVERIFY(pet.currentMessage().isEmpty());
        }
        QCOMPARE(pet.findChildren<StickerPopup*>().size(), 1);
        QVERIFY(area.contains(popup->geometry()));
        QVERIFY(popup->geometry().left() > pet.geometry().center().x() + pet.petSize() / 3);
        pet.move(area.right() - pet.width() - 4, area.top() + 6);
        QVERIFY(area.contains(popup->geometry()));
        QVERIFY(popup->geometry().right() < pet.geometry().center().x() - pet.petSize() / 3);
        pet.hideSticker();
        pet.perform(Action::Nod, -1, false);
        QVERIFY(!pet.stickerVisible());
        pet.perform(Action::Cheer, -1, false, true);
        QVERIFY(!pet.stickerVisible());
        pet.hide();
        pet.setPlayback(71, true, QStringLiteral("demo"));
        QVERIFY(!pet.stickerVisible());
    }

    void reducedMotionKeepsTheExpressionReadable()
    {
        DesktopPetWindow pet;
        pet.show();
        const auto previous = qApp->property("qtMusicReducedMotion");
        qApp->setProperty("qtMusicReducedMotion", true);
        pet.perform(Action::Feed);
        qApp->setProperty("qtMusicReducedMotion", previous);
        auto* popup = pet.findChild<StickerPopup*>("desktopPetSticker");
        QVERIFY(popup && popup->isVisible());
        QCOMPARE(popup->stickerScale(), 1.0);
        QCOMPARE(popup->stickerOpacity(), 1.0);
        QTRY_VERIFY_WITH_TIMEOUT(!pet.stickerVisible(), StickerPopup::kTotalMs + 500);
    }

    /// One picture or one line per interaction.
    void stickerAndSpeechBubbleNeverShareTheScreen()
    {
        DesktopPetWindow window;
        window.show();
        QVERIFY(!window.stickerVisible());

        window.perform(Action::Pet);
        QVERIFY(window.stickerVisible());
        QVERIFY2(window.currentMessage().isEmpty(),
                 "a mapped action must show the face instead of the line");

        // An action with no face of its own hands the corner back to the text.
        window.perform(Action::Welcome);
        QVERIFY(!window.stickerVisible());
        QVERIFY2(!window.currentMessage().isEmpty(), "the line should be back");

        // And a sticker asked for while a line is up takes the line down.
        window.showSticker(Sticker::Cry);
        QVERIFY(window.stickerVisible());
        QVERIFY(window.currentMessage().isEmpty());

        // Hiding the pet must not leave a portrait floating over the desktop.
        window.hide();
        QVERIFY(!window.stickerVisible());
    }

    /// The submenu can send each mood without interrupting the current action.
    void contextMenuListsEveryStickerAndFiresIt()
    {
        DesktopPetWindow window;
        QMenu menu;
        window.buildMenu(menu);
        QMenu* stickers = nullptr;
        for (QAction* action : menu.actions()) {
            if (action->text() == QStringLiteral("表情")) stickers = action->menu();
        }
        QVERIFY2(stickers, "the context menu has no expression submenu");

        QStringList labels;
        for (QAction* action : stickers->actions()) labels << action->text();
        QStringList expected;
        for (const auto sticker : DesktopPet::allStickers())
            expected << DesktopPet::stickerLabel(sticker);
        QCOMPARE(labels, expected);

        // A sticker is a reaction, not a state: poking her mood from the menu
        // must not knock her out of whatever she was doing.
        const Action before = window.action();
        for (auto* choice : stickers->actions()) {
            choice->trigger();
            QVERIFY(window.stickerVisible());
            const auto* popup = window.findChild<StickerPopup*>("desktopPetSticker");
            QVERIFY(popup);
            QCOMPARE(popup->accessibleName(), choice->text());
            QCOMPARE(window.action(), before);
        }
    }

    /// Only the host knows whether the transport actually moved -- a menu
    /// command lands on a player that is free to refuse. So the
    /// mood has to follow the reported state, not the gesture.
    void playbackMoodFollowsTheHostState()
    {
        DesktopPetWindow window;
        window.show();

        window.setPlayback(1, false, QString());
        QVERIFY2(!window.stickerVisible(), "a report of the existing state is not an event");

        window.setPlayback(1, true, QStringLiteral("一首歌"));
        QVERIFY(window.stickerVisible());
        QTest::qWait(StickerPopup::kTotalMs);
        QVERIFY(!window.stickerVisible());

        window.setPlayback(1, true, QStringLiteral("一首歌"));
        QVERIFY2(!window.stickerVisible(), "repeat reports must not re-fire the reaction");

        // The pause mood is only reached with dancing switched off: a pause from
        // a dance is answered by the wind-down instead. That path is covered by
        // pauseIsAnsweredByTheWindDownNotByASticker.
        window.setDanceEnabled(false);
        window.setPlayback(1, false, QStringLiteral("一首歌"));
        QVERIFY(window.stickerVisible());
        window.hide();
    }

    void renderChatReviewArtifacts()
    {
        const QString output = qEnvironmentVariable("QTMUSIC_PET_REVIEW_DIR");
        if (output.isEmpty()) QSKIP("Set QTMUSIC_PET_REVIEW_DIR to save chat visual review artifacts.");
        const QVariant previousMotion = qApp->property("qtMusicReducedMotion");
        qApp->setProperty("qtMusicReducedMotion", true);
        const auto restoreMotion = qScopeGuard([&] { qApp->setProperty("qtMusicReducedMotion", previousMotion); });
        QVERIFY(QDir().mkpath(output));
        const auto previousTheme = QtMusicTheme::themeById(ThemeRuntime::instance().current().themeId);
        const auto restoreTheme = qScopeGuard([&] { ThemeRuntime::instance().apply(*qApp, previousTheme); });
        ThemeRuntime::instance().apply(*qApp, QtMusicTheme::themeById(QStringLiteral("studio_light")));
        MusicCommandRuntime runtime([] {
            return QJsonObject{{QStringLiteral("state"), QStringLiteral("playing")},
                {QStringLiteral("title"), QStringLiteral("夜晚的爵士")},
                {QStringLiteral("artist"), QStringLiteral("音乐馆")}};
        });
        DesktopPetWindow pet;
        pet.setChatCapabilityObject(&runtime);
        pet.show();
        QTest::mouseDClick(&pet, Qt::LeftButton, Qt::NoModifier, pet.rect().center());
        auto* popup = pet.chatPopup();
        auto* input = popup->findChild<MusicLineEdit*>(QStringLiteral("petChatInput"));
        auto* feedback = popup->findChild<QLabel*>(QStringLiteral("petChatFeedback"));
        QTRY_VERIFY(input->hasFocus());
        QVERIFY(popup->grab().save(output + QStringLiteral("/chat-light.png")));
        input->setText(QStringLiteral("/status"));
        QTest::keyClick(input, Qt::Key_Return);
        QTRY_VERIFY(feedback->text().contains(QStringLiteral("夜晚的爵士")));
        input->setText(QStringLiteral("帮我找一些适合今晚听的音乐"));
        const auto dark = QtMusicTheme::themeById(QStringLiteral("stage_dark"));
        ThemeRuntime::instance().apply(*qApp, dark);
        QCoreApplication::processEvents();
        QCOMPARE(input->palette().color(QPalette::Base), dark.panelColor);
        QVERIFY(!popup->testAttribute(Qt::WA_TranslucentBackground));
        QVERIFY(popup->grab().save(output + QStringLiteral("/chat-dark.png")));
        const QImage inputImage = input->grab().toImage();
        QVERIFY2(inputImage.pixelColor(inputImage.width() / 2, 5).lightness() < 100,
                 "The input must paint the new dark theme, not cached light-theme colors.");
        const auto messages = popup->findChildren<QTextBrowser*>(QStringLiteral("petBubbleText"));
        QVERIFY(!messages.isEmpty());
        for (auto* message : messages) {
            const QImage pixels = message->viewport()->grab().toImage();
            int readablePixels = 0;
            for (int y = 0; y < pixels.height(); ++y)
                for (int x = 0; x < pixels.width(); ++x)
                    if (pixels.pixelColor(x, y).lightness() > 160) ++readablePixels;
            QVERIFY2(readablePixels > 10, "Chat text must remain legible after switching to the dark theme.");
        }
    }

    void renderReviewArtifacts()
    {
        const QString output = qEnvironmentVariable("QTMUSIC_PET_REVIEW_DIR");
        if (output.isEmpty()) QSKIP("Set QTMUSIC_PET_REVIEW_DIR to save visual review artifacts.");
        QVERIFY(QDir().mkpath(output));
        // Sheet actions and clip actions both need a stable per-action file name,
        // and the clip-only actions have no sheet name of their own.
        const auto artifactName = [](Action action) {
            const QString clip = DesktopPet::Animation::clipName(action);
            return clip.isEmpty() ? DesktopPet::Animation::sheetName(action)
                                  : QStringLiteral("clip-") + clip;
        };
        PetHost host;
        DesktopPetPlugin plugin;
        plugin.setCore(&host); plugin.initialize(); plugin.startPlugin();
        plugin.widget()->resize(760, 850);
        plugin.widget()->show();
        QTest::qWait(100);
        QVERIFY(plugin.widget()->grab().save(output + QStringLiteral("/settings.png")));
        DesktopPetWindow pet;
        pet.setPointerInteractionEnabled(false);
        pet.show();
        plugin.widget()->hide();
        QVERIFY(plugin.stopPlugin());
        QList<Action> rendered = {Action::Welcome, Action::Pet, Action::Feed,
                                  Action::Play, Action::Sleep, Action::Wake,
                                  Action::Dance, Action::DanceEnd, Action::Sing,
                                  Action::WalkLeft, Action::WalkRight, Action::Drag};
        for (const Action gesture : DesktopPet::allGestures()) rendered << gesture;
        if (qEnvironmentVariableIntValue("QTMUSIC_PET_EXPORT_FRAMES") == 1) {
            captureSequences(pet,output,rendered);
            if (QTest::currentTestFailed()) return;
        }
        // The compact review includes every pose, even with no sequence export.
        rendered.prepend(Action::Idle);
        rendered.append(Action::Protest);
        for (const auto action : rendered) {
            pet.perform(action);
            QTest::qWait(420);
            QVERIFY(pet.grab().save(output + QLatin1Char('/') + artifactName(action) + QStringLiteral(".png")));
        }
        // The expression pop-up is a window of its own, so pet.grab() cannot see
        // it, and its translucent background means a raw grab is unreadable.
        // Composited over the pale grey the pet is designed to stand on, one file
        // per mood.
        const QPoint corner = QGuiApplication::primaryScreen()->availableGeometry().topLeft();
        for (const auto sticker : DesktopPet::allStickers()) {
            StickerPopup popup;
            popup.showSticker(QPixmap(QStringLiteral(":/desktop_pet/stickers/%1.png")
                                          .arg(DesktopPet::stickerName(sticker))), 320, corner);
            QTest::qWait(int((StickerPopup::kPopSeconds + StickerPopup::kSettleSeconds) * 1000) + 80);
            QImage canvas(320, 320, QImage::Format_RGB32);
            canvas.fill(QColor(232, 233, 237));
            QPainter painter(&canvas);
            painter.drawPixmap(0, 0, popup.grab());
            painter.end();
            QVERIFY(canvas.save(QStringLiteral("%1/sticker-%2.png").arg(
                output, DesktopPet::stickerName(sticker))));
        }
    }
private:
    static void captureSequences(DesktopPetWindow& pet, const QString& output, const QList<Action>& rendered)
    {
        // Capture on the GUI thread, encode off it. Limit the pending QImages
        // even when the disk cannot keep up with a high-DPI recording.
        QSemaphore capacity(4);
        std::atomic_bool saved{true};
        QThreadPool writers;
        writers.setMaxThreadCount(2);
        const auto enqueue = [&](const QString& folder, int index) {
            const auto file = folder + QStringLiteral("/frame_%1.png").arg(index,2,10,QLatin1Char('0'));
            capacity.acquire();
            writers.start([file, image = pet.grab().toImage(), &capacity, &saved] {
                if (!image.save(file)) saved = false;
                capacity.release();
            });
        };
        const QString sequence = output + QStringLiteral("/sequence");
        QVERIFY(QDir().mkpath(sequence));
        QElapsedTimer timeline;
        const auto waitForFrame = [&](int frame) {
            const int ms = frame * 1000 / 30 - int(timeline.elapsed());
            if (ms <= 0) {
                QCoreApplication::processEvents();
                return;
            }
            QEventLoop loop;
            QTimer::singleShot(ms, Qt::PreciseTimer, &loop, &QEventLoop::quit);
            loop.exec();
        };
        const auto* idle = pet.findChild<QMovie*>(QStringLiteral("petClip-idle"));
        QVERIFY(idle);
        int blinkAt = -1;
        timeline.start();
        for (int frame = 0; frame < 300; ++frame) {
            waitForFrame(frame);
            QCOMPARE(pet.action(), Action::Idle);
            if (idle->currentFrameNumber() >= 195 && blinkAt < 0) blinkAt = frame;
            enqueue(sequence,frame);
        }
        QVERIFY(blinkAt >= 0);
        qInfo() << "First recorded blink at sample" << blinkAt << "of 300 at 30 fps";
        // Capture the real mouse path, including a lifted pose and the
        // first paint after release. Do not substitute perform(Protest).
        const QString drop = output + QStringLiteral("/sequence-clip-protest");
        QVERIFY(QDir().mkpath(drop));
        pet.move(QGuiApplication::primaryScreen()->availableGeometry().center() - pet.rect().center());
        const QPoint grab = pet.rect().center();
        QTest::mousePress(&pet, Qt::LeftButton, Qt::NoModifier, grab);
        QTest::mouseMove(&pet, grab + QPoint(45, -28));
        QCOMPARE(pet.action(), Action::Drag);
        timeline.restart();
        for (int frame = 0; frame < 150; ++frame) {
            waitForFrame(frame);
            if (frame == 30) {
                QTest::mouseRelease(&pet, Qt::LeftButton, Qt::NoModifier, grab);
                QCOMPARE(pet.action(), Action::Protest);
            }
            QVERIFY(pet.action() != Action::Welcome);
            if (frame < 30) QVERIFY(!pet.stickerVisible());
            if (frame == 30) QVERIFY(pet.stickerVisible());
            enqueue(drop,frame);
        }
        QCOMPARE(pet.action(), Action::Idle);
        for (const auto action : rendered) {
            const QString dir = output + "/sequence-clip-" + DesktopPet::Animation::clipName(action);
            QVERIFY(QDir().mkpath(dir));
            // Record entrances, steady loops and the landing of each one-shot.
            const int frames = action == Action::Sleep || action == Action::DanceEnd ? 90
                             : action == Action::Dance ? 75
                             : DesktopPet::Animation::clipPlaysOnce(action) ? 210 : 40;
            pet.perform(action);
            timeline.restart();
            for (int frame = 0; frame < frames; ++frame) {
                waitForFrame(frame+1);
                enqueue(dir,frame);
            }
        }
        writers.waitForDone();
        QVERIFY(saved.load());
    }
};

// Keep the standalone executable's usual QTest CLI. CTest partitions its slots
// so new tests automatically join the daily suite and no test runs twice.
int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    app.setAttribute(Qt::AA_Use96Dpi);
    DesktopPetTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    auto args = app.arguments();
    if (args.size() < 3 || args[1] != "--pet-group")
        return QTest::qExec(&test, argc, argv);
    args.removeAt(1);
    const auto group = args.takeAt(1);
    const QSet<QByteArray> clips{
        "sidePeeksKeepTheirAspectRatioAndBlink", "windowPlaysWholeIdleWithoutSkippingOrStalling",
        "idleClipKeepsFeetPlantedAndBlinksOnce", "clipActionsDecodeAsAnimatedAlphaWebp",
        "clipCanvasesShareOneScale", "sidePeekPairMatchesAcrossTheFlip",
        "recoveredActionPlaysEveryStage", "recoveryCanBeReplayedAndInterrupted",
        "gesturePlaysThroughAndParksOnItsLanding", "sleepPlaysTheEntranceOnceThenRepeatsTheTail",
        "dancePlaysTheEntranceOnceThenLoopsForever", "pauseIsAnsweredByTheWindDownNotByASticker",
        "windDownParksOnItsLanding", "windDownStaysParkedOnItsLanding",
        "allActionsUseContinuousMotion", "interruptedActionsKeepOpaqueArtwork",
        "touchVideoPlaysOnceAndReturnsWithoutTruncation", "bundledArtworkMatchesMotionManifest",
        "shoesMeetShadowAtEverySupportedScale", "generatedDancePresetsDecodeAndPersist",
        "everyStickerIsBundledAsAlphaArtWithoutChromaLeak", "renderChatReviewArtifacts", "renderReviewArtifacts"
    };
    const auto& meta = DesktopPetTest::staticMetaObject;
    const auto original = args.size();
    for (int i = meta.methodOffset(); i < meta.methodCount(); ++i) {
        const auto method = meta.method(i);
        const auto name = method.name();
        if (method.methodType() != QMetaMethod::Slot || method.access() != QMetaMethod::Private ||
            method.parameterCount() || name.endsWith("_data") || name == "init" || name == "cleanup" ||
            name == "initTestCase" || name == "cleanupTestCase")
            continue;
        const auto suite = name == "hostActivityStillAllowsAShortInwardWalkAndPointerGreeting"
                               ? "timing" : clips.contains(name) ? "clips" : "interaction";
        if (group == suite)
            args.append(QString::fromLatin1(name));
    }
    if (args.size() == original) {
        qCritical() << "Empty desktop pet test group" << group;
        return 2;
    }
    return QTest::qExec(&test, args);
}
#include "tst_desktoppet.moc"
