#include "visualizerplugin.h"
#include "qtmusic_tool_readme.h"
#include "visualizerwidget.h"
#include "widgets/pagetransitioncontroller.h"
#include "interface/PluginEvents.h"
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

namespace {
const QString Prefix = QStringLiteral("Visualizer/v1/");
}
VisualizerPlugin::VisualizerPlugin(QObject* parent) : QObject(parent) {}
VisualizerPlugin::~VisualizerPlugin() { cleanup(); }
IBaseEventBus* VisualizerPlugin::eventManager() const { return m_core ? m_core->eventManager() : nullptr; }
IDatabaseManager* VisualizerPlugin::databaseManager() const { return m_core ? m_core->databaseManager() : nullptr; }
ILogManager* VisualizerPlugin::logManager() const { return m_core ? m_core->logManager() : nullptr; }
IHttpClientManager* VisualizerPlugin::httpClientManager() const { return m_core ? m_core->httpClientManager() : nullptr; }
IConfigManager* VisualizerPlugin::configManager() const { return m_core ? m_core->configManager() : nullptr; }
IThemeManager* VisualizerPlugin::themeManager() const { return m_core ? m_core->themeManager() : nullptr; }
QByteArray VisualizerPlugin::toolReadme() const { return QByteArray(qtMusicToolReadme); }

QJsonObject VisualizerPlugin::invokeTool(const QString& command, const QJsonObject& args, QString* error)
{
    if (!m_running || m_quiescing || !m_page || !m_canvas) { *error = "PLUGIN_TOOL_UNAVAILABLE"; return {}; }
    auto* mode = m_page->findChild<QComboBox*>("visualizerMode");
    auto* motion = m_page->findChild<QCheckBox*>("visualizerSmooth");
    auto* intensity = m_page->findChild<QSlider*>("visualizerIntensity");
    if (!mode || !motion || !intensity) { *error = "PLUGIN_TOOL_UNAVAILABLE"; return {}; }
    if (command == "plugin.visual.mode") {
        const auto index = args.value("mode").toInt(-1);
        if (index < 0 || index >= mode->count()) { *error = "INVALID_ARGUMENTS"; return {}; }
        mode->setCurrentIndex(index);
        return {{"mode",mode->currentIndex()},{"message",tr("可视化样式为%1。").arg(mode->currentText())}};
    }
    if (command == "plugin.visual.intensity") {
        const int value = args.value("value").toInt(-1);
        if (value < intensity->minimum() || value > intensity->maximum()) { *error = "INVALID_ARGUMENTS"; return {}; }
        intensity->setValue(value);
        return {{"value",intensity->value()},{"message",tr("动感强度为 %1%。").arg(intensity->value())}};
    }
    if (command == "plugin.visual.motion" && args.value("enabled").isBool()) {
        motion->setChecked(args.value("enabled").toBool());
        return {{"enabled",motion->isChecked()},
                {"message",motion->isChecked() ? tr("已打开可视化动效。") : tr("已关闭可视化动效。")}};
    }
    *error = "INVALID_ARGUMENTS";
    return {};
}

bool VisualizerPlugin::initialize()
{
    if (!m_page) buildPage();
    return eventManager() != nullptr;
}
bool VisualizerPlugin::startPlugin()
{
    if (m_running) return true;
    if (!initialize()) return false;
    m_running = true; m_quiescing = false;
    eventManager()->subscribe(PluginEvents::MusicPlaybackSnapshot, {this, SLOT(onPlayback(QString,QVariantMap))});
    if (themeManager()) themeManager()->registerWidget(QStringLiteral("qt_music.visualizer"), m_page);
    refreshSubscription();
    return true;
}
bool VisualizerPlugin::stopPlugin()
{
    m_running = false; m_quiescing = false; m_playing = false; m_session = 0;
    if (eventManager()) eventManager()->unsubscribeAll(this);
    m_audioSubscribed = false;
    if (m_canvas) m_canvas->setPlayback(0, false);
    if (m_page) m_page->setEnabled(false);

    return true;
}
void VisualizerPlugin::cleanup()
{
    stopPlugin();
    if (m_page) m_page->removeEventFilter(this);
    delete m_page.data();
}
QWidget* VisualizerPlugin::widget() const { return m_page; }
QIcon VisualizerPlugin::widgetIcon() const { return QIcon(QStringLiteral(":/images/music.png")); }
bool VisualizerPlugin::beginQuiesce(const QDeadlineTimer&)
{
    m_quiescing = true;
    if (eventManager()) eventManager()->unsubscribeAll(this);
    m_audioSubscribed = false;
    if (m_canvas) m_canvas->reset();
    if (m_page) m_page->setEnabled(false);

    return true;
}
void VisualizerPlugin::cancelPendingOperations() { if (m_canvas) m_canvas->reset(); }
bool VisualizerPlugin::resumeAfterRollback()
{
    if (!m_running || !m_page || !eventManager()) return false;
    m_quiescing = false;
    eventManager()->subscribe(PluginEvents::MusicPlaybackSnapshot, {this, SLOT(onPlayback(QString,QVariantMap))});
    refreshSubscription();
    return true;
}
bool VisualizerPlugin::eventFilter(QObject* object, QEvent* event)
{
    if (object == m_page) {
        if (event->type() == QEvent::ParentChange || event->type() == QEvent::Resize
            || event->type() == QEvent::Show) updatePresentation();
        if (event->type() == QEvent::Hide) {
            if (eventManager()) eventManager()->unsubscribe(PluginEvents::MusicAudioFrame, this);
            m_audioSubscribed = false;
            if (m_canvas) m_canvas->reset();
        } else if (event->type() == QEvent::Show) refreshSubscription();
    }
    return QObject::eventFilter(object, event);
}
void VisualizerPlugin::refreshSubscription()
{
    const bool wanted = m_running && !m_quiescing && m_playing && m_page && m_page->isVisible() && m_canvas;
    if (eventManager() && wanted != m_audioSubscribed) {
        if (wanted) eventManager()->subscribe(PluginEvents::MusicAudioFrame, {this, SLOT(onAudio(QString,QVariantMap))});
        else eventManager()->unsubscribe(PluginEvents::MusicAudioFrame, this);
        m_audioSubscribed = wanted;
    }
    if (m_page) m_page->setEnabled(m_running && !m_quiescing);
}
void VisualizerPlugin::onPlayback(const QString&, const QVariantMap& payload)
{
    if (!m_running || m_quiescing || !m_canvas) return;
    m_playing = payload.value(QStringLiteral("playing")).toBool();
    m_session = payload.value(QStringLiteral("sessionId")).toULongLong();
    m_canvas->setPlayback(m_session, m_playing);
    refreshSubscription();
}
void VisualizerPlugin::onAudio(const QString&, const QVariantMap& payload)
{
    if (m_running && !m_quiescing && m_audioSubscribed && m_canvas) m_canvas->setFrame(payload);
}
void VisualizerPlugin::savePreference(const QString& key, const QVariant& value)
{
    if (m_running && !m_quiescing && configManager()) {
        configManager()->set(Prefix + key, value);
        configManager()->save();
    }
}
void VisualizerPlugin::buildPage()
{
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("visualizerPage"));
    page->setProperty("pluginPage", true);
    page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_page = page;
    page->installEventFilter(this);
    connect(page, &QObject::destroyed, this, [this] {
        if (eventManager()) eventManager()->unsubscribe(PluginEvents::MusicAudioFrame, this);
        m_audioSubscribed = false;
    });
    auto* content = page;
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(16);
    auto* title = new QLabel(QStringLiteral("音乐可视化"), content);
    title->setProperty("textRole", QStringLiteral("title"));
    auto* heading = new QHBoxLayout;
    heading->setSpacing(12);
    heading->addWidget(title);
    heading->addStretch();
    layout->addLayout(heading);
    auto* controlsCard = new QFrame(content);
    controlsCard->setObjectName(QStringLiteral("visualizerControls"));
    controlsCard->setProperty("surfaceRole",QStringLiteral("panel"));
    auto* controlsLayout = new QHBoxLayout(controlsCard);
    controlsLayout->setContentsMargins(16,10,16,10);
    controlsLayout->setSpacing(12);
    auto* modes = new QComboBox;
    modes->setObjectName(QStringLiteral("visualizerMode"));
    modes->addItems({QStringLiteral("流光频谱"), QStringLiteral("星环脉冲"), QStringLiteral("粒子音浪")});
    modes->setCurrentIndex(qBound(0, configManager() ? configManager()->get(Prefix + QStringLiteral("mode"), 2).toInt() : 2, 2));
    modes->setAccessibleName(QStringLiteral("可视化呈现方式"));
    modes->setMinimumWidth(126);
    heading->addWidget(modes);
    auto* settings = new QPushButton(QStringLiteral("效果设置"), content);
    settings->setObjectName(QStringLiteral("visualizerSettingsToggle"));
    settings->setCheckable(true);
    settings->setToolTip(QStringLiteral("调整动态效果和动感强度"));
    heading->addWidget(settings);
    controlsCard->hide();
    PageTransitionController::watch(controlsCard);
    connect(settings, &QPushButton::toggled, controlsCard, &QWidget::setVisible);
    auto* smooth = new QCheckBox(QStringLiteral("动态效果"));
    smooth->setObjectName(QStringLiteral("visualizerSmooth"));
    smooth->setChecked(configManager() ? configManager()->get(Prefix + QStringLiteral("smooth"), true).toBool() : true);
    smooth->setToolTip(QStringLiteral("关闭后停用粒子、扩散和旋转，只显示实时频谱。"));
    controlsLayout->addWidget(smooth);
    controlsLayout->addStretch();
    auto* intensityLabel = new QLabel(QStringLiteral("动感强度"));
    auto* intensity = new QSlider(Qt::Horizontal);
    intensity->setObjectName(QStringLiteral("visualizerIntensity"));
    intensity->setRange(50, 150);
    intensity->setValue(configManager() ? configManager()->get(Prefix + QStringLiteral("intensity"), 110).toInt() : 110);
    intensity->setAccessibleName(QStringLiteral("动感强度"));
    intensityLabel->setBuddy(intensity);
    intensity->setMaximumWidth(200);
    controlsLayout->addWidget(intensityLabel);
    controlsLayout->addWidget(intensity, 1);
    auto* intensityValue = new QLabel(QStringLiteral("%1%").arg(intensity->value()),controlsCard);
    intensityValue->setObjectName(QStringLiteral("visualizerIntensityValue"));
    intensityValue->setMinimumWidth(42);
    intensityValue->setProperty("textRole",QStringLiteral("utility"));
    controlsLayout->addWidget(intensityValue);
    layout->addWidget(controlsCard);
    connect(intensity,&QSlider::valueChanged,intensityValue,[intensityValue](int value) { intensityValue->setText(QStringLiteral("%1%").arg(value)); });
    m_canvas = new VisualizerWidget;
    m_canvas->setMinimumSize(180, 160);
    m_canvas->setProperty("motionLive",true);
    m_canvas->setMode(modes->currentIndex()); m_canvas->setSmooth(smooth->isChecked());
    m_canvas->setIntensity(intensity->value()/100.0);
    layout->addWidget(m_canvas, 1);
    connect(modes, &QComboBox::currentIndexChanged, this, [this](int mode) {
        if (!m_running || m_quiescing || !m_canvas) return;
        m_canvas->setMode(mode); savePreference(QStringLiteral("mode"), mode);
        PageTransitionController::install(m_canvas)->reveal();
    });
    connect(smooth, &QCheckBox::toggled, this, [this](bool enabled) {
        if (!m_running || m_quiescing || !m_canvas) return;
        m_canvas->setSmooth(enabled); savePreference(QStringLiteral("smooth"), enabled);
    });
    connect(intensity, &QSlider::valueChanged, this, [this](int value) {
        if (!m_running || m_quiescing || !m_canvas) return;
        m_canvas->setIntensity(value/100.0); savePreference(QStringLiteral("intensity"), value);
    });
    page->setProperty("motionLive",true);
    PageTransitionController::watch(page);

}

void VisualizerPlugin::updatePresentation()
{
    if (!m_page || !m_page->layout()) return;
    const bool embedded = m_page->parentWidget()
        && m_page->parentWidget()->property("immersiveVisualizationHost").toBool();
    const int inset = embedded ? 0 : m_page->width() < 800 ? 20 : 36;
    m_page->layout()->setContentsMargins(inset, embedded ? 0 : 28, inset, embedded ? 0 : 24);
}
