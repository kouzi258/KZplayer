#include "widgets/pageinsets.h"
#include "desktoppetplugin.h"
#include "desktoppetwindow.h"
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
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>
#include <QTabWidget>

namespace {
const QString ConfigPrefix = QStringLiteral("DesktopPet/v1/");
const QString PluginId = QStringLiteral("qt_music.desktop_pet");
const QString VoiceEnabledKey = QStringLiteral("DeepSeekVoice/v1/autoRead");
QString danceLabel(const QString& path)
{
    if (path.isEmpty()) return QStringLiteral("轻轻摇摆（默认）");
    if (path == QStringLiteral(":/desktop_pet/dance-side-step.gif")) return QStringLiteral("左右踏步舞 · 舒缓循环");
    if (path == QStringLiteral(":/desktop_pet/dance-hand-wave.gif")) return QStringLiteral("抬手摆裙舞 · 舒缓循环");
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
    return QIcon(sheet.copy(0, 0, sheet.width() / 3, sheet.height()));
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
    if (!m_status) return;
    QString status = !m_showPet ? QStringLiteral("桌宠已隐藏，打开上方开关就会回来。")
        : !m_playing ? QStringLiteral("待机陪伴中 · 播放一首歌，她就会跟着跳舞。")
        : !m_dance ? QStringLiteral("正在安静陪你听歌 · 随音乐跳舞已关闭。")
        : m_pet && m_pet->audioFresh() ? QStringLiteral("随音乐起舞 · 正在响应音量、低频与节拍。")
        : QStringLiteral("随音乐起舞 · 基础律动（暂未收到音频分析）。");
    if (m_playing && !m_title.isEmpty()) status += QStringLiteral("\n正在播放：%1").arg(m_title);
    m_status->setText(status);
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
    auto* scroll = new QScrollArea;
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
    PageInsets::apply(body, 880);
    auto* title = new QLabel(QStringLiteral("桌面伙伴"));
    QFont titleFont = title->font();
    titleFont.setPixelSize(23);
    titleFont.setBold(true);
    title->setFont(titleFont);
    title->setProperty("textRole", QStringLiteral("title"));
    title->setWordWrap(true);
    layout->addWidget(title);
    auto* subtitle = new QLabel(QStringLiteral("鲸鱼娘，陪你听歌，也陪你度过日常。"));
    subtitle->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(subtitle);

    auto* hero = new QFrame;
    hero->setObjectName(QStringLiteral("petHero"));
    hero->setProperty("surfaceRole", QStringLiteral("panel"));
    hero->setFrameShape(QFrame::StyledPanel);
    auto* heroLayout = new QHBoxLayout(hero);
    auto* portrait = new QLabel;
    const QPixmap sheet(QStringLiteral(":/desktop_pet/idle.png"));
    portrait->setPixmap(sheet.copy(0, 0, sheet.width() / 3, sheet.height())
                            .scaled(112, 112, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    portrait->setFixedSize(120, 120);
    heroLayout->addWidget(portrait);
    auto* intro = new QLabel(QStringLiteral("你好呀，今天听什么？\n\n单击摸摸头，拖动陪你换个位置。\n播放音乐时，我会跟着节拍摇摆。"));
    intro->setWordWrap(true);
    heroLayout->addWidget(intro, 1);
    layout->addWidget(hero);
    auto* settingsTabs = new QTabWidget(body);
    settingsTabs->setObjectName(QStringLiteral("petSettingsTabs"));
    auto makeTab = [settingsTabs](const QString& title) {
        auto* page = new QWidget(settingsTabs);
        auto* rows = new QVBoxLayout(page);
        rows->setContentsMargins(16,16,16,16);
        rows->setSpacing(12);
        rows->setAlignment(Qt::AlignTop);
        settingsTabs->addTab(page,title);
        return rows;
    };
    auto* preferences = makeTab(QStringLiteral("陪伴设置"));
    auto* interactions = makeTab(QStringLiteral("互动动作"));
    auto* danceSettings = makeTab(QStringLiteral("舞蹈与外观"));
    settingsTabs->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Minimum);
    layout->addWidget(settingsTabs);

    m_visibleBox = new QCheckBox(QStringLiteral("显示桌宠"));
    m_visibleBox->setObjectName(QStringLiteral("petVisible"));
    m_visibleBox->setChecked(m_showPet);
    m_danceBox = new QCheckBox(QStringLiteral("随音乐跳舞"));
    m_danceBox->setObjectName(QStringLiteral("petDance"));
    m_danceBox->setChecked(m_dance);
    auto* topBox = new QCheckBox(QStringLiteral("始终置顶"));
    topBox->setObjectName(QStringLiteral("petAlwaysOnTop"));
    topBox->setChecked(m_onTop);
    auto* toggles = new QHBoxLayout;
    toggles->addWidget(m_visibleBox); toggles->addWidget(m_danceBox); toggles->addWidget(topBox);
    toggles->addStretch();
    preferences->addLayout(toggles);
    m_autoWalkBox = new QCheckBox(QStringLiteral("自由走动"));
    m_autoWalkBox->setObjectName(QStringLiteral("petAutoWalk"));
    m_autoWalkBox->setChecked(m_pet->autoWalkEnabled());
    m_autoWalkBox->setToolTip(QStringLiteral("待机时偶尔在当前屏幕散步；聊天、听歌或鼠标靠近时让位。关闭后仍会原地做小动作。"));
    preferences->addWidget(m_autoWalkBox);
    connect(m_autoWalkBox, &QCheckBox::toggled, this, [this](bool enabled) {
        if (m_pet) m_pet->setAutoWalkEnabled(enabled);
    });
    m_pointerBox = new QCheckBox(QStringLiteral("鼠标停留时回应"));
    m_pointerBox->setObjectName(QStringLiteral("petPointerInteraction"));
    m_pointerBox->setChecked(m_pet->pointerInteractionEnabled());
    m_pointerBox->setToolTip(QStringLiteral("鼠标在小汐身上停留片刻，她会点头回应；不会反复打断动作或唤醒睡眠。"));
    preferences->addWidget(m_pointerBox);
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
    m_voiceBox = new QCheckBox(QStringLiteral("开启语音助手"));
    m_voiceBox->setObjectName(QStringLiteral("petVoiceEnabled"));
    m_voiceBox->setChecked(m_voiceEnabled);
    m_voiceBox->setToolTip(QStringLiteral("开启后用小汐的元气声线朗读新回复；关闭会立即停止朗读。"));
    preferences->addWidget(m_voiceBox);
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
    sizing->addWidget(m_sizeSlider, 1);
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
    gestureRow->addWidget(new QLabel(QStringLiteral("新增小动作")));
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
        m_pet->show();
        const int selected = gestureChoice->currentData().toInt();
        if (selected < 0) m_pet->dockToEdge(DesktopPetWindow::DockEdge::Bottom);
        else m_pet->perform(static_cast<DesktopPet::Action>(selected));
    });
    interactions->addLayout(gestureRow);
    auto* gestureHint = new QLabel(QStringLiteral("小汐会在散步和点头、伸懒腰、思考、哈欠、欢呼、坐下之间交替。\n鼠标停留时会回应，聊天或听歌时会停下散步。其它动作可在这里体验，也可右键桌宠 → 小动作。"));
    gestureHint->setWordWrap(true);
    gestureHint->setProperty("textRole", QStringLiteral("secondary"));
    interactions->addWidget(gestureHint);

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
            m_pet->show(); m_pet->perform(action);
        });
    }
    interactions->addLayout(actions);
    m_status = new QLabel;
    m_status->setObjectName(QStringLiteral("petStatus"));
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(m_status);

    auto* gifRow = new QHBoxLayout;
    auto* importGif = new QPushButton(QStringLiteral("自定义舞蹈 GIF…"));
    importGif->setObjectName(QStringLiteral("petImportGif"));
    auto* defaultGif = new QPushButton(QStringLiteral("恢复轻轻摇摆"));
    defaultGif->setObjectName(QStringLiteral("petDefaultDance"));
    gifRow->addWidget(importGif); gifRow->addWidget(defaultGif); gifRow->addStretch();
    danceSettings->addLayout(gifRow);
    auto* presets = new QHBoxLayout;
    const QList<QPair<QString, QString>> dances = {
        {QStringLiteral("左右踏步舞"), QStringLiteral("side-step")},
        {QStringLiteral("抬手摆裙舞"), QStringLiteral("hand-wave")}};
    for (const auto& dance : dances) {
        auto* button = new QPushButton(dance.first);
        button->setObjectName(QStringLiteral("petDancePreset-%1").arg(dance.second));
        presets->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, key = dance.second] {
            if (!m_running || !m_pet) return;
            const QString path = QStringLiteral(":/desktop_pet/dance-%1.gif").arg(key);
            QString error;
            if (!m_pet->loadDanceClip(path, &error)) { m_gifLabel->setText(error); return; }
            m_gifPath = path;
            m_gifLabel->setText(danceLabel(path));
            saveSettings();
            m_pet->show();
            m_pet->perform(DesktopPet::Action::Dance);
        });
    }
    presets->addStretch();
    danceSettings->addLayout(presets);
    m_gifLabel = new QLabel(danceLabel(m_gifPath));
    m_gifLabel->setObjectName(QStringLiteral("petDanceLabel"));
    m_gifLabel->setTextFormat(Qt::PlainText);
    m_gifLabel->setWordWrap(true);
    m_gifLabel->setProperty("textRole", QStringLiteral("secondary"));
    danceSettings->addWidget(m_gifLabel);
    connect(importGif, &QPushButton::clicked, this, [this] {
        // Non-modal, owned by the plugin page so hot unload also closes this dialog.
        auto* dialog = new QFileDialog(m_page, QStringLiteral("选择舞蹈 GIF/WebP"), QString(), QStringLiteral("GIF/WebP 动画 (*.gif *.webp)"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setFileMode(QFileDialog::ExistingFile);
        dialog->setOption(QFileDialog::DontUseNativeDialog);
        connect(dialog, &QFileDialog::fileSelected, this, [this](const QString& path) {
            if (!m_pet || !m_gifLabel) return;
            QString error;
            if (!m_pet->loadDanceClip(path, &error)) { m_gifLabel->setText(error); return; }
            m_gifPath = path;
            m_gifLabel->setText(danceLabel(path));
            saveSettings();
        });
        dialog->open();
    });
    connect(defaultGif, &QPushButton::clicked, this, [this] {
        if (!m_pet) return;
        m_pet->loadDanceClip({}); m_gifPath.clear();
        m_gifLabel->setText(danceLabel({})); saveSettings();
    });
    auto* help = new QLabel(QStringLiteral("单击：摸头 / 唤醒　·　双击：打开聊天输入框\n拖拽：移动　·　滚轮：缩放　·　右键：播放控制、喂食、玩球、唱歌、走路和隐藏\n小汐支持自然聊天和音乐请求，对话自动保存。密钥读取用户环境变量 TalkModel Api。\n右键「表情」可以叫出喜、怒、哀、乐、惊讶、哭哭六张表情。\n自由走动会在待机动作之间穿插短距离散步，靠近边缘会向内走；可以随时关闭。\n鼠标停留约一秒会点头回应，同一次停留只回应一次；聊天、听歌和睡觉时不打扰。\n每累计 18–40 秒可用待机时间做一次动作，操作播放器不再打断这个计时。\n拖到左、右、下边缘可探头收起，点击恢复。未互动 2 分钟睡觉、4 分钟醒来、5 分钟主动撒娇（需配置模型）。播放音乐不计待机。隐藏后可在这里找回。"));
    help->setWordWrap(true);
    help->setProperty("textRole", QStringLiteral("secondary"));
    auto* helpToggle = new QPushButton(QStringLiteral("操作说明"),body);
    helpToggle->setObjectName(QStringLiteral("petHelpToggle"));
    helpToggle->setCheckable(true);
    helpToggle->setProperty("quietAction",true);
    help->setVisible(false);
    layout->addWidget(helpToggle,0,Qt::AlignLeft);
    connect(helpToggle,&QPushButton::toggled,help,&QWidget::setVisible);
    layout->addWidget(help);
    layout->addStretch();
    auto* credit = new QLabel(QStringLiteral(
        "同人形象，非 DeepSeek 官方产品。角色：ZipZipPipe；基础动画图集："
        "<a href=\"https://github.com/vlln/whale-girl\">vlln/whale-girl</a>（MIT）。"
        "部分扩展动作由 AI 生成。"));
    credit->setOpenExternalLinks(true); credit->setWordWrap(true);
    credit->setProperty("textRole", QStringLiteral("secondary"));
    layout->addWidget(credit);
    PageTransitionController::watch(scroll);
    refreshStatus();
}
