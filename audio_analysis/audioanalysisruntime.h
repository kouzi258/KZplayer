#ifndef AUDIOANALYSISRUNTIME_H
#define AUDIOANALYSISRUNTIME_H

#include "audioanalysisframe.h"
#include "pcmframequeue.h"
#include "playbackcoordinator.h"

#include <QElapsedTimer>
#include <QObject>
#include <QUrl>

class QThread;
class QTimer;

namespace AudioAnalysis
{
class AudioAnalysisBus;
class AudioAnalysisWorker;
class VlcAnalysisTap;

class AudioAnalysisRuntime final : public QObject
{
    Q_OBJECT

public:
    explicit AudioAnalysisRuntime(QObject* parent = nullptr);
    AudioAnalysisRuntime(VlcAnalysisTap* tap,
                         QObject* parent);
    ~AudioAnalysisRuntime() override;

    AudioAnalysisBus* bus() const;
    void shutdown();

public slots:
    void setMedia(quint64 sessionId,
                  const PlayableMedia& media);
    void invalidateSession(quint64 sessionId);
    void updatePlayback(const PlaybackSnapshot& snapshot);

private slots:
    void onConsumerCountChanged(int count);
    void onFrameAnalyzed(const AudioAnalysis::Frame& frame);
    void onDiagnosticsChanged(
        const AudioAnalysis::Diagnostics& diagnostics);
    void onTapUnavailable(quint64 sessionId,
                          const QString& reason);

private:
    void initialize();
    bool playbackNeedsAnalysis() const;
    void evaluateLifecycle();
    bool ensureTapStarted();
    void restartAnalysisAt(qint64 positionMs);
    void resynchronizeAfterSeek(qint64 positionMs);
    void armStallWatchdog();
    void checkForStalledAnalysis();
    void pauseAnalysis();
    void deactivateAnalysis();
    void publishAvailability(Availability availability,
                             qint64 driftMs = 0);
    void correctDrift();

    PcmFrameQueue m_queue;
    AudioAnalysisBus* m_bus;
    VlcAnalysisTap* m_tap;
    QThread* m_workerThread;
    AudioAnalysisWorker* m_worker;
    QTimer* m_consumerGraceTimer;
    QTimer* m_stallWatchdog;
    QElapsedTimer m_lastDriftCorrection;
    QElapsedTimer m_lastAnalysisFrame;
    PlaybackSnapshot m_snapshot;
    QUrl m_mediaUrl;
    quint64 m_mediaSessionId = 0;
    quint64 m_lastProducedFrames = 0;
    quint64 m_lastDroppedFrames = 0;
    bool m_workerRunning = false;
    bool m_tapPlaying = false;
    bool m_tapUnavailable = false;
    bool m_shutdown = false;
    int m_stallRecoveryAttempts = 0;
};
}

#endif // AUDIOANALYSISRUNTIME_H
