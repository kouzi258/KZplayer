#include "visualizerplugin.h"
#include "visualizerwidget.h"
#include "interface/PluginEvents.h"
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QScrollArea>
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
    auto* page = new QScrollArea;
    page->setObjectName(QStringLiteral("visualizerPage"));
    page->setProperty("pluginPage", true);
    page->setWidgetResizable(true);
    page->setFrameShape(QFrame::NoFrame);
    m_page = page;
    page->installEventFilter(this);
    connect(page, &QObject::destroyed, this, [this] {
        if (eventManager()) eventManager()->unsubscribe(PluginEvents::MusicAudioFrame, this);
        m_audioSubscribed = false;
    });
    auto* content = new QWidget;
    page->setWidget(content);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(12, 10, 12, 12);
    layout->setSpacing(10);
    auto* controls = new QHBoxLayout;
    auto* modeLabel = new QLabel(QStringLiteral("呈现方式"));
    auto* modes = new QComboBox;
    modes->setObjectName(QStringLiteral("visualizerMode"));
    modes->addItems({QStringLiteral("流光频谱"), QStringLiteral("星环脉冲"), QStringLiteral("粒子音浪")});
    modes->setCurrentIndex(qBound(0, configManager() ? configManager()->get(Prefix + QStringLiteral("mode"), 2).toInt() : 2, 2));
    modes->setAccessibleName(QStringLiteral("可视化呈现方式"));
    modeLabel->setBuddy(modes);
    auto* smooth = new QCheckBox(QStringLiteral("动态效果"));
    smooth->setObjectName(QStringLiteral("visualizerSmooth"));
    smooth->setChecked(configManager() ? configManager()->get(Prefix + QStringLiteral("smooth"), true).toBool() : true);
    smooth->setToolTip(QStringLiteral("关闭后停用粒子、扩散和旋转，只显示实时频谱。"));
    controls->addWidget(modeLabel); controls->addWidget(modes); controls->addStretch(); controls->addWidget(smooth);
    layout->addLayout(controls);
    auto* intensityRow = new QHBoxLayout;
    auto* intensityLabel = new QLabel(QStringLiteral("动感强度"));
    auto* intensity = new QSlider(Qt::Horizontal);
    intensity->setObjectName(QStringLiteral("visualizerIntensity"));
    intensity->setRange(50, 150);
    intensity->setValue(configManager() ? configManager()->get(Prefix + QStringLiteral("intensity"), 110).toInt() : 110);
    intensity->setAccessibleName(QStringLiteral("动感强度"));
    intensityLabel->setBuddy(intensity);
    intensityRow->addWidget(intensityLabel);
    intensityRow->addWidget(intensity, 1);
    intensityRow->addWidget(new QLabel(QStringLiteral("柔和 — 强烈")));
    layout->addLayout(intensityRow);
    m_canvas = new VisualizerWidget;
    m_canvas->setMode(modes->currentIndex()); m_canvas->setSmooth(smooth->isChecked());
    m_canvas->setIntensity(intensity->value()/100.0);
    layout->addWidget(m_canvas, 1);
    connect(modes, &QComboBox::currentIndexChanged, this, [this](int mode) {
        if (!m_running || m_quiescing || !m_canvas) return;
        m_canvas->setMode(mode); savePreference(QStringLiteral("mode"), mode);
    });
    connect(smooth, &QCheckBox::toggled, this, [this](bool enabled) {
        if (!m_running || m_quiescing || !m_canvas) return;
        m_canvas->setSmooth(enabled); savePreference(QStringLiteral("smooth"), enabled);
    });
    connect(intensity, &QSlider::valueChanged, this, [this](int value) {
        if (!m_running || m_quiescing || !m_canvas) return;
        m_canvas->setIntensity(value/100.0); savePreference(QStringLiteral("intensity"), value);
    });

}
