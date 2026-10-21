#include "musicvisualizationbridge.h"
#include "audioanalysisbus.h"
#include "interface/IBaseEventBus.h"
#include "interface/PluginEvents.h"
#include <QTimer>

namespace AudioAnalysis {
MusicVisualizationBridge::MusicVisualizationBridge(
    IBaseEventBus* events, AudioAnalysisBus* analysis, QObject* parent)
    : QObject(parent), m_events(events), m_eventOwner(dynamic_cast<QObject*>(events)), m_analysis(analysis)
{
    m_events->subscribe(PluginEvents::MusicPlaybackCommand,
        {this, SLOT(onCommand(QString,QVariantMap))});
    connect(analysis, &AudioAnalysisBus::frameReady,
            this, &MusicVisualizationBridge::onFrame);
    auto* timer = new QTimer(this);
    timer->setInterval(250);
    connect(timer, &QTimer::timeout, this, &MusicVisualizationBridge::refreshConsumers);
    timer->start();
    if (m_eventOwner) connect(m_eventOwner, &QObject::destroyed, this, [this, timer] {
        timer->stop();
        m_events = nullptr;
        if (m_analysis) m_analysis->unregisterConsumer(this);
    });
}

MusicVisualizationBridge::~MusicVisualizationBridge()
{
    if (m_events && m_eventOwner) m_events->unsubscribeAll(this);
    if (m_analysis) m_analysis->unregisterConsumer(this);
}

void MusicVisualizationBridge::updatePlayback(const PlaybackSnapshot& snapshot)
{
    m_snapshot = {
        {QStringLiteral("sessionId"), QVariant::fromValue(snapshot.sessionId)},
        {QStringLiteral("playing"), snapshot.status == PlaybackStatus::Playing},
        {QStringLiteral("seeking"), snapshot.seeking},
        {QStringLiteral("positionMs"), snapshot.positionMs},
        {QStringLiteral("durationMs"), snapshot.durationMs},
        {QStringLiteral("currentIndex"), snapshot.currentIndex},
        {QStringLiteral("queueSize"), snapshot.queueSize},
        {QStringLiteral("title"), snapshot.currentItem.title},
        {QStringLiteral("artist"), snapshot.currentItem.artist},
        {QStringLiteral("album"), snapshot.currentItem.album}
    };
    if (m_events) m_events->publish(PluginEvents::MusicPlaybackSnapshot, m_snapshot);
}

void MusicVisualizationBridge::refreshConsumers()
{
    if (!m_events || !m_analysis) return;
    if (m_events->subscriberCount(PluginEvents::MusicAudioFrame) > 0)
        m_analysis->registerConsumer(this);
    else
        m_analysis->unregisterConsumer(this);
    // Replay once for a newly subscribed plugin. Ordinary playback updates
    // already publish snapshots; a 250 ms unconditional replay overloads the
    // UI event bus while a song is playing.
    const int subscribers =
        m_events->subscriberCount(PluginEvents::MusicPlaybackSnapshot);
    if (subscribers > m_snapshotSubscribers)
        m_events->publish(PluginEvents::MusicPlaybackSnapshot, m_snapshot);
    m_snapshotSubscribers = subscribers;
}

void MusicVisualizationBridge::onFrame(const Frame& frame)
{
    if (!m_events || !m_snapshot.value(QStringLiteral("playing")).toBool()
        || frame.sessionId != m_snapshot.value(QStringLiteral("sessionId")).toULongLong())
        return;
    QVariantList bands;
    bands.reserve(int(frame.bands.size()));
    for (float band : frame.bands) bands.append(band);
    QVariantList visualBands;
    visualBands.reserve(int(frame.visualBands.size()));
    for (float band : frame.visualBands) visualBands.append(band);
    QVariantList spectralMagnitudes;
    spectralMagnitudes.reserve(int(frame.spectralMagnitudes.size()));
    for (float value : frame.spectralMagnitudes) spectralMagnitudes.append(value);
    m_events->publish(PluginEvents::MusicAudioFrame, {
        {QStringLiteral("sessionId"), QVariant::fromValue(frame.sessionId)},
        {QStringLiteral("rms"), frame.rms},
        {QStringLiteral("peak"), frame.peak},
        {QStringLiteral("bands"), bands},
        {QStringLiteral("visualBands"), visualBands},
        {QStringLiteral("spectralMagnitudes"), spectralMagnitudes},
        {QStringLiteral("timestampMs"), frame.playbackTimestampMs},
        {QStringLiteral("bass"), frame.bands[0]},
        {QStringLiteral("beat"), frame.beatStrength},
        {QStringLiteral("confidence"), frame.beatConfidence}
    });
}

void MusicVisualizationBridge::onCommand(const QString&, const QVariantMap& payload)
{
    const QString command = payload.value(QStringLiteral("command")).toString();
    if (command == QStringLiteral("toggle") || command == QStringLiteral("previous")
        || command == QStringLiteral("next"))
        emit commandRequested(command);
}
}
