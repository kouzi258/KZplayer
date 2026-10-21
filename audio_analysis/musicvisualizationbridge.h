#pragma once

#include "audioanalysisframe.h"
#include "playbackcoordinator.h"
#include <QObject>
#include <QPointer>
#include <QVariantMap>

class IBaseEventBus;
namespace AudioAnalysis {
class AudioAnalysisBus;

// Host-owned boundary: no player objects or decoding callbacks cross the DLL seam.
class MusicVisualizationBridge final : public QObject
{
    Q_OBJECT
public:
    MusicVisualizationBridge(IBaseEventBus* events, AudioAnalysisBus* analysis,
                             QObject* parent = nullptr);
    ~MusicVisualizationBridge() override;
    void updatePlayback(const PlaybackSnapshot& snapshot);

signals:
    void commandRequested(const QString& command);

private slots:
    void refreshConsumers();
    void onCommand(const QString& event, const QVariantMap& payload);
    void onFrame(const AudioAnalysis::Frame& frame);

private:
    IBaseEventBus* m_events;
    QPointer<QObject> m_eventOwner;
    QPointer<AudioAnalysisBus> m_analysis;
    QVariantMap m_snapshot;
    int m_snapshotSubscribers = 0;
};
}
