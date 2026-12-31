#include "widgets/pageinsets.h"
#include "desktoppetplugin.h"
#include "desktoppetwindow.h"
#include "petcontrols.h"
#include "petpreview.h"
#include "widgets/elidedlabel.h"
#include "petchatpopup.h"
#include "widgets/pagetransitioncontroller.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <QTabWidget>

namespace {
const QString ConfigPrefix = QStringLiteral("DesktopPet/v1/");
const QString PluginId = QStringLiteral("qt_music.desktop_pet");
const QString VoiceEnabledKey = QStringLiteral("DeepSeekVoice/v1/autoRead");
QString activityLabel(DesktopPet::Action action)
{
    using DesktopPet::Action;
    switch (action) {
    case Action::Pet: return QStringLiteral("小汐正享受摸头。");
    case Action::Feed: return QStringLiteral("正在吃小鱼干。");
    case Action::Play: return QStringLiteral("正和你一起玩球。");
    case Action::Dance: return QStringLiteral("小汐正在跳舞。");
    case Action::Sing: return QStringLiteral("小汐正在唱歌。");
    case Action::Sleep: return QStringLiteral("小汐睡着了，点一下就能叫醒她。");
    case Action::Wake: return QStringLiteral("小汐醒啦。");
    case Action::Drag: return QStringLiteral("小汐被抓起来了。");
    case Action::Protest: return QStringLiteral("小汐叉起了腰。");
    case Action::WalkLeft: return QStringLiteral("正往左边散步。");
    case Action::WalkRight: return QStringLiteral("正往右边散步。");
    default: break;
    }
    const auto label = DesktopPet::gestureLabel(action);
    return label.isEmpty() ? QStringLiteral("点点小汐，摸摸她的头。")
                           : QStringLiteral("小动作  ·  ") + label;
}

QString danceLabel(const QString& path)
{
    if (path.isEmpty()) return QStringLiteral("轻轻摇摆（默认）");
    if (path == QStringLiteral(":/desktop_pet/dance-side-step.webp")) return QStringLiteral("左右踏步舞 · 舒缓循环");
    if (path == QStringLiteral(":/desktop_pet/dance-hand-wave.webp")) return QStringLiteral("抬手摆裙舞 · 舒缓循环");
    return QFileInfo(path).fileName();
}
}

DesktopPetPlugin::DesktopPetPlugin(QObject* parent) : QObject(parent)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(350);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] {
        if (configManager()) configManager()->save();
    });
}

DesktopPetPlugin::~DesktopPetPlugin() { cleanup(); }
QString DesktopPetPlugin::name() const { return QStringLiteral("鲸鱼娘桌宠"); }
QString DesktopPetPlugin::version() const { return QStringLiteral("1.0.0"); }
QString DesktopPetPlugin::description() const { return QStringLiteral("蓝发鲸鱼娘，陪你听歌、随音乐起舞。"); }
QString DesktopPetPlugin::author() const { return QStringLiteral("QtMusic"); }
IBaseEventBus* DesktopPetPlugin::eventManager() const { return m_core ? m_core->eventManager() : nullptr; }
IDatabaseManager* DesktopPetPlugin::databaseManager() const { return m_core ? m_core->databaseManager() : nullptr; }
ILogManager* DesktopPetPlugin::logManager() const { return m_core ? m_core->logManager() : nullptr; }
IHttpClientManager* DesktopPetPlugin::httpClientManager() const { return m_core ? m_core->httpClientManager() : nullptr; }
IConfigManager* DesktopPetPlugin::configManager() const { return m_core ? m_core->configManager() : nullptr; }
IThemeManager* DesktopPetPlugin::themeManager() const { return m_core ? m_core->themeManager() : nullptr; }

bool DesktopPetPlugin::initialize()
{
    if (!m_pet) {
        const auto read = [this](const QString& key, const QVariant& fallback) {
            return configManager() ? configManager()->get(ConfigPrefix + key, fallback) : fallback;
        };
        m_showPet = read(QStringLiteral("visible"), true).toBool();
        m_dance = read(QStringLiteral("dance"), true).toBool();
        m_voiceEnabled = configManager() ? configManager()->get(VoiceEnabledKey, true).toBool() : true;
        m_onTop = read(QStringLiteral("alwaysOnTop"), true).toBool();
        m_gifPath = read(QStringLiteral("danceGif"), QString()).toString();
        if (m_gifPath == QStringLiteral(":/desktop_pet/dance-hand-wave.gif") ||
            m_gifPath == QStringLiteral(":/desktop_pet/dance-side-step.gif"))
            m_gifPath = m_gifPath.chopped(3) + QStringLiteral("webp");
        m_pet = new DesktopPetWindow;
        m_pet->setPetSize(read(QStringLiteral("size"), 220).toInt());
        m_pet->setDanceEnabled(m_dance);
        m_pet->setVoiceEnabled(m_voiceEnabled);
        m_pet->setAutoWalkEnabled(read(QStringLiteral("autoWalk"), true).toBool());
        m_pet->setPointerInteractionEnabled(read(QStringLiteral("pointerInteraction"), true).toBool());
        m_pet->setAlwaysOnTop(m_onTop);
        const QVariant position = read(QStringLiteral("position"), QVariant());
        if (position.canConvert<QPoint>()) m_pet->move(position.toPoint());
        m_pet->keepOnScreen();
        const int savedEdge = read(QStringLiteral("dockEdge"), 0).toInt();
        if (savedEdge >= 1 && savedEdge <= 3)
            m_pet->dockToEdge(static_cast<DesktopPetWindow::DockEdge>(savedEdge));
        QString error;
        if (!m_pet->loadDanceClip(m_gifPath, &error)) m_gifPath.clear();
        connect(m_pet, &DesktopPetWindow::visibilityChanged, this, [this](bool visible) {
            if (!m_running) return;
            m_showPet = visible;
            if (m_visibleBox) {
                const QSignalBlocker guard(m_visibleBox);
                m_visibleBox->setChecked(visible);
            }
            updateAudioSubscription();
            saveSettings();
        });
        connect(m_pet, &DesktopPetWindow::danceEnabledChanged, this, [this](bool enabled) {
            m_dance = enabled;
            if (m_danceBox) {
                const QSignalBlocker guard(m_danceBox);
                m_danceBox->setChecked(enabled);
            }
            updateAudioSubscription();
            saveSettings();
        });
        connect(m_pet, &DesktopPetWindow::placementChanged, this, &DesktopPetPlugin::saveSettings);
        connect(m_pet, &DesktopPetWindow::placementChanged, this, &DesktopPetPlugin::refreshStatus);
        connect(m_pet, &DesktopPetWindow::autoWalkEnabledChanged, this, [this](bool enabled) {
            if (m_autoWalkBox) { const QSignalBlocker guard(m_autoWalkBox); m_autoWalkBox->setChecked(enabled); }
            saveSettings();
        });
        connect(m_pet, &DesktopPetWindow::pointerInteractionEnabledChanged, this, [this](bool enabled) {
            if (m_pointerBox) { const QSignalBlocker guard(m_pointerBox); m_pointerBox->setChecked(enabled); }
            saveSettings();
        });
        connect(m_pet, &DesktopPetWindow::voiceEnabledChanged, this, [this](bool enabled) {
            m_voiceEnabled = enabled;
            if (m_voiceBox) {
                const QSignalBlocker guard(m_voiceBox);
                m_voiceBox->setChecked(enabled);
            }
            saveSettings();
            publishVoiceSettings();
        });
        connect(m_pet, &DesktopPetWindow::sizeChanged, this, [this](int size) {
            if (m_sizeSlider) { const QSignalBlocker guard(m_sizeSlider); m_sizeSlider->setValue(size); }
            saveSettings();
        });
        connect(m_pet, &DesktopPetWindow::playbackCommand, this, [this](const QString& command) {
            if (m_running && eventManager()) eventManager()->publish(PluginEvents::MusicPlaybackCommand,
                {{QStringLiteral("command"), command}});
        });
        connect(m_pet, &DesktopPetWindow::settingsRequested, this, [this] {
            if (eventManager()) eventManager()->publish(PluginEvents::PluginWidgetOpenRequested,
                {{QStringLiteral("pluginId"), PluginId}});
        });
    }
    if (!m_page) buildPage();
    return true;
}

bool DesktopPetPlugin::startPlugin()
{
    if (m_running) return true;
    if (!initialize()) return false;
    m_running = true;
    if (eventManager()) eventManager()->subscribe(PluginEvents::MusicPlaybackSnapshot,
        {this, SLOT(onPlayback(QString,QVariantMap))});
    if (eventManager()) eventManager()->subscribe(PluginEvents::AssistantVoiceSettingsQuery,
        {this, SLOT(onVoiceSettingsQuery(QString,QVariantMap))});
    if (themeManager()) {
        themeManager()->registerWidget(PluginId, m_page);
        themeManager()->registerWidget(PluginId, m_pet->chatPopup());
    }
    auto* capabilities = dynamic_cast<IHostCapabilityProvider*>(m_core);
    m_pet->setChatCapabilityObject(capabilities
        ? capabilities->hostCapability(PluginCapabilities::MusicCommands) : nullptr);
    m_pet->chatPopup()->setAssistantCapabilityObject(capabilities
        ? capabilities->hostCapability(PluginCapabilities::AssistantChat) : nullptr);
    m_pet->setVisible(m_showPet);
    if (m_preview) m_preview->setRunning(true);
    updateAudioSubscription();
    refreshStatus();
    publishVoiceSettings();
    return true;
}

bool DesktopPetPlugin::stopPlugin()
{
    if (!m_running) return true;
    saveSettings();
    m_running = false;
    if (m_preview) m_preview->setRunning(false);
    publishVoiceSettings();
    if (eventManager()) eventManager()->unsubscribeAll(this);
    if (m_page) {
        const auto dialogs = m_page->findChildren<QFileDialog*>();
        for (auto* dialog : dialogs) delete dialog;
    }
    if (m_pet) {
        m_pet->chatPopup()->shutdown();
        m_pet->chatPopup()->setAssistantCapabilityObject(nullptr);
        m_pet->setChatCapabilityObject(nullptr);
        m_pet->setPlayback(0, false, {});
        m_pet->hide();
    }
    m_saveTimer.stop();
    if (configManager()) configManager()->save();
    return true;
}

void DesktopPetPlugin::cleanup()
{
    stopPlugin();
    delete m_pet.data();
    delete m_page.data();
}

QWidget* DesktopPetPlugin::widget() const { return m_page; }
QIcon DesktopPetPlugin::widgetIcon() const
{
    const QPixmap sheet(QStringLiteral(":/desktop_pet/idle.png"));
    QIcon icon(sheet.copy(0, 0, sheet.width() / 3, sheet.height()));
    // Supply both reactions with the icon. The shell needs no dependency on
    // this plugin's identifier, window or resource paths.
    for (auto mood : {DesktopPet::Sticker::Happy, DesktopPet::Sticker::Joy}) {
        const QPixmap art(QStringLiteral(":/desktop_pet/stickers/%1.png").arg(DesktopPet::stickerName(mood)));
        if (!art.isNull())
            icon.addPixmap(art.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation),
                           QIcon::Active, mood == DesktopPet::Sticker::Happy ? QIcon::Off : QIcon::On);
    }
    return icon;
}

void DesktopPetPlugin::updateAudioSubscription()
{
    if (!eventManager()) return;
    if (m_running && m_pet && m_pet->isVisible() && m_dance)
        eventManager()->subscribe(PluginEvents::MusicAudioFrame, {this, SLOT(onAudio(QString,QVariantMap))});
    else
        eventManager()->unsubscribe(PluginEvents::MusicAudioFrame, this);
    refreshStatus();
}

void DesktopPetPlugin::onPlayback(const QString&, const QVariantMap& payload)
{
    if (!m_running || !m_pet) return;
    m_playing = payload.value(QStringLiteral("playing")).toBool();
    m_title = payload.value(QStringLiteral("title")).toString();
    m_pet->setPlayback(payload.value(QStringLiteral("sessionId")).toULongLong(), m_playing, m_title);
    refreshStatus();
}

void DesktopPetPlugin::onAudio(const QString&, const QVariantMap& payload)
{
    if (!m_running || !m_pet || !m_pet->isVisible() || !m_dance) return;
    m_pet->setAudio(payload.value(QStringLiteral("sessionId")).toULongLong(),
                   payload.value(QStringLiteral("rms")).toDouble(),
                   payload.value(QStringLiteral("bass")).toDouble(),
                   payload.value(QStringLiteral("beat")).toDouble(),
                   payload.value(QStringLiteral("confidence")).toDouble());
}

void DesktopPetPlugin::refreshStatus()
{
    if (!m_pet || !m_status || !m_preview || !m_stageTag) return;
    const bool docked = m_pet->dockedEdge() != DesktopPetWindow::DockEdge::None;
    m_stageTag->setText(!m_showPet ? QStringLiteral("仅在本页预览")
        : docked ? QStringLiteral("已贴边收起") : QStringLiteral("桌面陪伴中"));
    m_preview->setSong(m_playing && m_dance, m_gifPath);
    const auto action = m_preview->currentAction();
    const bool music = m_playing && !m_title.isEmpty() &&
        (action == DesktopPet::Action::Idle || action == DesktopPet::Action::Dance);
    const QString status = m_showPet && docked ? QStringLiteral("点击探头回到桌面。")
        : music ? QStringLiteral("正在听  ·  %1").arg(m_title) : activityLabel(action);
    if (m_status->text() != status) {
        m_status->setText(status);
        m_status->setToolTip(status);
    }
}

void DesktopPetPlugin::selectDance(const QString& path)
{
    if (!m_running || !m_pet || !m_preview || !m_gifLabel || !m_page) return;
    QString error;
    const bool loaded = m_pet->loadDanceClip(path, &error);
    if (loaded) m_gifPath = path;
    for (auto* button : m_page->findChildren<QPushButton*>()) {
        const auto source = button->property("petDanceFile");
        if (source.isValid()) button->setChecked(source.toString() == m_gifPath);
    }
    const auto caption = loaded ? QStringLiteral("当前舞蹈  ·  ") + danceLabel(m_gifPath) : error;
    m_gifLabel->setText(caption);
    m_gifLabel->setToolTip(caption);
    if (!loaded) return;
    saveSettings();
    refreshStatus();
    m_preview->perform(DesktopPet::Action::Dance);
}

void DesktopPetPlugin::publishVoiceSettings()
{
    if (eventManager()) eventManager()->publish(PluginEvents::AssistantVoiceConfigure,
        {{QStringLiteral("enabled"), m_voiceEnabled}, {QStringLiteral("active"), m_running}},
        IBaseEventBus::PublishMode::Sync);
}

void DesktopPetPlugin::onVoiceSettingsQuery(const QString&, const QVariantMap&)
{
    if (m_running) publishVoiceSettings();
}

void DesktopPetPlugin::saveSettings()
{
    if (!m_running || !m_pet || !configManager()) return;
    configManager()->setMultiple({
        {ConfigPrefix + QStringLiteral("visible"), m_showPet},
        {ConfigPrefix + QStringLiteral("dance"), m_dance},
        {ConfigPrefix + QStringLiteral("autoWalk"), m_pet->autoWalkEnabled()},
        {ConfigPrefix + QStringLiteral("pointerInteraction"), m_pet->pointerInteractionEnabled()},
        {VoiceEnabledKey, m_voiceEnabled},
        {ConfigPrefix + QStringLiteral("alwaysOnTop"), m_onTop},
        {ConfigPrefix + QStringLiteral("size"), m_pet->petSize()},
        {ConfigPrefix + QStringLiteral("position"), m_pet->pos()},
        {ConfigPrefix + QStringLiteral("dockEdge"), int(m_pet->dockedEdge())},
        {ConfigPrefix + QStringLiteral("danceGif"), m_gifPath}
    });
    m_saveTimer.start();
}

void DesktopPetPlugin::buildPage()
{
    auto* scroll = new DesktopPet::CompanionPage;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setObjectName(QStringLiteral("desktopPetPage"));
    scroll->setProperty("pluginPage", true);
    m_page = scroll;
    auto* body = new QWidget;
    scroll->setWidget(body);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(28, 26, 28, 24);
    layout->setSpacing(16);
    PageInsets::apply(body, 980);

    auto* hero = new DesktopPet::LakeScene(body);
    scroll->hero = hero;
    auto* heroLayout = new QHBoxLayout(hero);
    heroLayout->setContentsMargins(26,0,8,0);
    heroLayout->setSpacing(0);
    auto* caption = new QVBoxLayout;
    caption->setSpacing(8);
    caption->addStretch();
    auto* heading = new QHBoxLayout;
    heading->setSpacing(12);
    auto* title = new QLabel(QStringLiteral("小汐"),hero);
    title->setProperty("textRole", QStringLiteral("title"));
    heading->addWidget(title);
    m_stageTag = new QLabel(hero);
    m_stageTag->setObjectName(QStringLiteral("petStageTag"));
    m_stageTag->setProperty("textRole", QStringLiteral("secondary"));
    heading->addWidget(m_stageTag,0,Qt::AlignVCenter);
    heading->addStretch();
    caption->addLayout(heading);
    m_status = new ElidedLabel(hero);
    m_status->setObjectName(QStringLiteral("petStatus"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    caption->addWidget(m_status);
    caption->addSpacing(4);
    auto* quick = new QHBoxLayout;
    quick->setSpacing(9);
    auto* touch = new QPushButton(QStringLiteral("摸摸头"), hero);
    touch->setObjectName(QStringLiteral("petQuickTouch"));
    touch->setProperty("primary", true);
    auto* treat = new QPushButton(QStringLiteral("喂小鱼干"), hero);
    treat->setObjectName(QStringLiteral("petQuickFeed"));
    quick->addWidget(touch);
    quick->addWidget(treat);
    quick->addStretch();
    caption->addLayout(quick);
    caption->addStretch();
    heroLayout->addLayout(caption, 4);
    heroLayout->addStretch(2);
    m_preview = new PetPreview(m_pet, hero);
    heroLayout->addWidget(m_preview, 4);
    connect(touch, &QPushButton::clicked, m_preview, &PetPreview::touch);
    connect(m_preview, &PetPreview::actionChanged, this, [this, touch](DesktopPet::Action action) {
        touch->setText(action == DesktopPet::Action::Sleep ? QStringLiteral("叫醒她") : QStringLiteral("摸摸头"));
        refreshStatus();
    });
    connect(treat, &QPushButton::clicked, m_preview, [this] { m_preview->perform(DesktopPet::Action::Feed); });
    layout->addWidget(hero);
    layout->addWidget(DesktopPet::reactionStrip(m_preview, body));
    connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, m_preview, [this, hero](int offset) {
        m_preview->setInViewport(offset <= hero->geometry().bottom());
    });
    connect(m_preview, &PetPreview::interactionStarted, scroll, [scroll, hero] {
        if (scroll->verticalScrollBar()->value() > hero->geometry().top())
            scroll->verticalScrollBar()->setValue(0);
    });

    auto* settingsTabs = new DesktopPet::PetTabs(body);
    settingsTabs->setObjectName(QStringLiteral("petSettingsTabs"));
    auto makeTab = [settingsTabs](const QString& title) {
        auto* page = new QWidget(settingsTabs);
        auto* rows = new QVBoxLayout(page);
        rows->setContentsMargins(4,8,4,8);
        rows->setSpacing(7);
        rows->setAlignment(Qt::AlignTop);
        settingsTabs->addTab(page,title);
        return rows;
    };
    auto* preferences = makeTab(QStringLiteral("陪伴设置"));
    auto* interactions = makeTab(QStringLiteral("互动动作"));
    auto* danceSettings = makeTab(QStringLiteral("舞蹈与外观"));
    layout->addWidget(settingsTabs);

    m_visibleBox = new DesktopPet::Switch(QStringLiteral("显示桌宠"));
    m_visibleBox->setObjectName(QStringLiteral("petVisible"));
    m_visibleBox->setChecked(m_showPet);
    m_danceBox = new DesktopPet::Switch(QStringLiteral("随音乐跳舞"));
    m_danceBox->setObjectName(QStringLiteral("petDance"));
    m_danceBox->setChecked(m_dance);
    auto* topBox = new DesktopPet::Switch(QStringLiteral("始终置顶"));
    topBox->setObjectName(QStringLiteral("petAlwaysOnTop"));
    topBox->setChecked(m_onTop);

    m_autoWalkBox = new DesktopPet::Switch(QStringLiteral("自由走动"));
    m_autoWalkBox->setObjectName(QStringLiteral("petAutoWalk"));
    m_autoWalkBox->setChecked(m_pet->autoWalkEnabled());
    m_autoWalkBox->setToolTip(QStringLiteral("待机时偶尔在当前屏幕散步；聊天、听歌或鼠标靠近时让位。关闭后仍会原地做小动作。"));
    connect(m_autoWalkBox, &QCheckBox::toggled, this, [this](bool enabled) {
        if (m_pet) m_pet->setAutoWalkEnabled(enabled);
    });
    m_pointerBox = new DesktopPet::Switch(QStringLiteral("鼠标停留时回应"));
    m_pointerBox->setObjectName(QStringLiteral("petPointerInteraction"));
    m_pointerBox->setChecked(m_pet->pointerInteractionEnabled());
    m_pointerBox->setToolTip(QStringLiteral("鼠标在小汐身上停留片刻，她会点头送出笑脸。每次停留只回应一次，睡觉时不打扰。"));
    connect(m_pointerBox, &QCheckBox::toggled, this, [this](bool enabled) {
        if (m_pet) m_pet->setPointerInteractionEnabled(enabled);
    });
    connect(m_visibleBox, &QCheckBox::toggled, this, [this](bool visible) {
        if (m_running && m_pet) m_pet->setVisible(visible);
    });
    connect(m_danceBox, &QCheckBox::toggled, this, [this](bool enabled) {
        if (m_pet) m_pet->setDanceEnabled(enabled);
    });
    connect(topBox, &QCheckBox::toggled, this, [this](bool enabled) {
        m_onTop = enabled;
        if (m_pet) m_pet->setAlwaysOnTop(enabled);
        saveSettings();
    });
    m_voiceBox = new DesktopPet::Switch(QStringLiteral("开启语音助手"));
    m_voiceBox->setObjectName(QStringLiteral("petVoiceEnabled"));
    m_voiceBox->setChecked(m_voiceEnabled);
    m_voiceBox->setToolTip(QStringLiteral("开启后用小汐的元气声线朗读新回复；关闭会立即停止朗读。"));
    auto* toggles = new QGridLayout;
    toggles->setHorizontalSpacing(22);
    toggles->setVerticalSpacing(2);
    toggles->addWidget(m_visibleBox,0,0);
    toggles->addWidget(m_danceBox,0,1);
    toggles->addWidget(topBox,0,2);
    toggles->addWidget(m_autoWalkBox,1,0);
    toggles->addWidget(m_pointerBox,1,1);
    toggles->addWidget(m_voiceBox,1,2);
    for (int column = 0; column < 3; ++column) toggles->setColumnStretch(column,1);
    preferences->addLayout(toggles);
    connect(m_voiceBox, &QCheckBox::toggled, this, [this](bool enabled) {
        if (m_pet) m_pet->setVoiceEnabled(enabled);
    });
    auto* sizing = new QHBoxLayout;
    sizing->addWidget(new QLabel(QStringLiteral("桌宠大小")));
    m_sizeSlider = new QSlider(Qt::Horizontal);
    m_sizeSlider->setObjectName(QStringLiteral("petSize"));
    m_sizeSlider->setRange(120, 360);
    m_sizeSlider->setValue(m_pet->petSize());
    m_sizeSlider->setAccessibleName(QStringLiteral("桌宠大小"));
    sizing->setContentsMargins(7,0,7,0);
    sizing->addWidget(m_sizeSlider, 1);
    auto* pixels = new QLabel;
    pixels->setObjectName(QStringLiteral("petSizeValue"));
    pixels->setProperty("textRole", QStringLiteral("secondary"));
    const auto updatePixels = [pixels](int size) { pixels->setText(QStringLiteral("%1 px").arg(size)); };
    updatePixels(m_pet->petSize());
    connect(m_pet, &DesktopPetWindow::sizeChanged, pixels, updatePixels);
    sizing->addWidget(pixels);
    auto* reset = new QPushButton(QStringLiteral("找回桌宠"));
    reset->setObjectName(QStringLiteral("petResetPosition"));
    sizing->addWidget(reset);
    preferences->addLayout(sizing);
    connect(m_sizeSlider, &QSlider::valueChanged, this, [this](int size) { if (m_pet) m_pet->setPetSize(size); });
    connect(reset, &QPushButton::clicked, this, [this] {
        if (!m_running || !m_pet) return;
        m_pet->resetPosition(); m_pet->show(); m_pet->perform(DesktopPet::Action::Welcome);
    });

    auto* gestureRow = new QHBoxLayout;
    gestureRow->addWidget(new QLabel(QStringLiteral("小动作")));
    auto* gestureChoice = new QComboBox;
    gestureChoice->setObjectName(QStringLiteral("petGestureChoice"));
    for (const auto gesture : DesktopPet::allGestures())
        gestureChoice->addItem(DesktopPet::gestureLabel(gesture), int(gesture));
    gestureChoice->addItem(QStringLiteral("藏到下边缘"), -1);
    gestureRow->addWidget(gestureChoice, 1);
    auto* previewGesture = new QPushButton(QStringLiteral("播放动作"));
    previewGesture->setObjectName(QStringLiteral("petPreviewGesture"));
    gestureRow->addWidget(previewGesture);
    connect(previewGesture, &QPushButton::clicked, this, [this, gestureChoice] {
        if (!m_running || !m_pet) return;
        const int selected = gestureChoice->currentData().toInt();
        m_preview->perform(selected < 0 ? DesktopPet::Action::Peek
                           : static_cast<DesktopPet::Action>(selected), selected < 0);
    });
    interactions->addLayout(gestureRow);
    previewGesture->setToolTip(QStringLiteral("桌宠隐藏时只在本页播放，不会改变桌面位置。"));

    auto* actions = new QGridLayout;
    const QList<QPair<QString, DesktopPet::Action>> choices = {
        {QStringLiteral("摸摸头"), DesktopPet::Action::Pet},
        {QStringLiteral("喂小鱼干"), DesktopPet::Action::Feed},
        {QStringLiteral("玩球"), DesktopPet::Action::Play},
        {QStringLiteral("舞蹈试玩"), DesktopPet::Action::Dance},
        {QStringLiteral("唱首歌"), DesktopPet::Action::Sing},
        {QStringLiteral("睡一会儿"), DesktopPet::Action::Sleep},
        {QStringLiteral("向左走"), DesktopPet::Action::WalkLeft},
        {QStringLiteral("向右走"), DesktopPet::Action::WalkRight},
        {QStringLiteral("叫醒她"), DesktopPet::Action::Wake}};
    for (int i = 0; i < choices.size(); ++i) {
        auto* button = new QPushButton(choices[i].first);
        button->setObjectName(QStringLiteral("petAction%1").arg(i));
        button->setMinimumHeight(36);
        actions->addWidget(button, i / 3, i % 3);
        connect(button, &QPushButton::clicked, this, [this, action = choices[i].second] {
            if (!m_running || !m_pet) return;
            m_preview->perform(action);
        });
    }
    interactions->addLayout(actions);

    auto* presets = new QHBoxLayout;
    const QList<QPair<QString, QString>> dances = {
        {QStringLiteral("轻轻摇摆"), QString()},
        {QStringLiteral("左右踏步舞"), QStringLiteral("side-step")},
        {QStringLiteral("抬手摆裙舞"), QStringLiteral("hand-wave")}};
    for (const auto& dance : dances) {
        const QString path = dance.second.isEmpty() ? QString()
            : QStringLiteral(":/desktop_pet/dance-%1.webp").arg(dance.second);
        auto* button = new QPushButton(dance.first);
        button->setObjectName(path.isEmpty() ? QStringLiteral("petDefaultDance")
            : QStringLiteral("petDancePreset-%1").arg(dance.second));
        button->setProperty("petDanceFile",path);
        button->setCheckable(true);
        button->setChecked(m_gifPath == path);
        button->setIconSize(QSize(48,48));
        button->setMinimumHeight(68);
        button->setToolTip(QStringLiteral("设为随音乐播放的舞蹈，并立即预览"));
        presets->addWidget(button,1);
        connect(settingsTabs,&QTabWidget::currentChanged,button,[button,path](int index) {
            if (index == 2 && button->icon().isNull())
                button->setIcon(DesktopPet::danceThumbnail(path));
        });
        connect(button,&QPushButton::clicked,this,[this,path] { selectDance(path); });
    }
    danceSettings->addLayout(presets);
    auto* gifRow = new QHBoxLayout;
    auto* importGif = new QPushButton(QStringLiteral("导入 GIF / WebP…"));
    importGif->setObjectName(QStringLiteral("petImportGif"));
    gifRow->addWidget(importGif);
    m_gifLabel = new ElidedLabel;
    m_gifLabel->setObjectName(QStringLiteral("petDanceLabel"));
    m_gifLabel->setTextFormat(Qt::PlainText);
    m_gifLabel->setText(QStringLiteral("当前舞蹈  ·  ") + danceLabel(m_gifPath));
    m_gifLabel->setToolTip(m_gifLabel->text());
    m_gifLabel->setProperty("textRole", QStringLiteral("secondary"));
    gifRow->addWidget(m_gifLabel,1);
    danceSettings->addLayout(gifRow);
    connect(importGif, &QPushButton::clicked, this, [this] {
        // Non-modal, owned by the plugin page so hot unload also closes this dialog.
        auto* dialog = new QFileDialog(m_page, QStringLiteral("选择舞蹈 GIF/WebP"), QString(), QStringLiteral("GIF/WebP 动画 (*.gif *.webp)"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setFileMode(QFileDialog::ExistingFile);
        dialog->setOption(QFileDialog::DontUseNativeDialog);
        connect(dialog, &QFileDialog::fileSelected, this, &DesktopPetPlugin::selectDance);
        dialog->open();
    });
    auto* help = new QLabel(QStringLiteral(
        "点画面中的小汐可以摸头或叫醒她。点下方的表情就能送出气泡，不会打断动作。\n"
        "关闭「显示桌宠」后，动作只在本页播放。开启后，页面会跟随桌面上的小汐。\n"
        "在「舞蹈与外观」中点选舞蹈即可试跳并保存，也可以导入自己的 GIF 或 WebP 动图。\n\n"
        "在桌面上，单击摸头或唤醒，双击打开聊天，滚轮调整大小。右键可以控制播放、互动或隐藏。\n"
        "把小汐拖到屏幕左边、右边或下边就能收起她。点一下探头，或去「陪伴设置」点「找回桌宠」。\n"
        "空闲时，鼠标停留片刻会收到笑脸。每隔 70–110 秒小汐会做个动作，开启「自由走动」后也会散步。\n"
        "没有播放音乐时，闲置 2 分钟后小汐会睡觉，4 分钟后醒来。配置模型后，5 分钟时她会主动撒娇一次。\n"
        "聊天和点歌使用环境变量 TalkModel Api 里的密钥。聊天记录会自动保存。"));
    help->setWordWrap(true);
    help->setProperty("textRole", QStringLiteral("secondary"));
    auto* helpToggle = new QPushButton(QStringLiteral("操作说明"),body);
    helpToggle->setObjectName(QStringLiteral("petHelpToggle"));
    helpToggle->setCheckable(true);
    helpToggle->setProperty("quietAction",true);
    help->setVisible(false);
    settingsTabs->setCornerWidget(helpToggle,Qt::TopRightCorner);
    connect(helpToggle,&QPushButton::toggled,help,&QWidget::setVisible);
    layout->addWidget(help);
    connect(helpToggle,&QPushButton::toggled,scroll,[scroll, help](bool expanded) {
        if (expanded) QTimer::singleShot(0,scroll,[scroll, help] { scroll->ensureWidgetVisible(help); });
    });
    auto* credit = new QLabel(QStringLiteral(
        "角色 ZipZipPipe  ·  动画 <a href=\"https://github.com/vlln/whale-girl\">vlln/whale-girl</a>（MIT）  ·  "
        "同人作品，非 DeepSeek 官方产品。部分动作由 AI 生成。"));
    credit->setOpenExternalLinks(true); credit->setWordWrap(true);
    credit->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(credit);
    layout->addStretch();
    PageTransitionController::watch(scroll);
    refreshStatus();
}
