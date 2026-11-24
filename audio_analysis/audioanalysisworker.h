#ifndef AUDIOANALYSISWORKER_H
#define AUDIOANALYSISWORKER_H

#include "audioanalysisframe.h"
#include "audioframeanalyzer.h"

#include <QObject>

class QTimer;

namespace AudioAnalysis
{
class PcmFrameQueue;

class AudioAnalysisWorker final : public QObject
{
    Q_OBJECT

public:
    explicit AudioAnalysisWorker(PcmFrameQueue* queue);

public slots:
    void start(quint64 sessionId);
    void stop();
    void reset(quint64 sessionId);

signals:
    void frameAnalyzed(const AudioAnalysis::Frame& frame);
    void diagnosticsChanged(
        const AudioAnalysis::Diagnostics& diagnostics);

private slots:
    void processNewestFrame();

private:
    PcmFrameQueue* m_queue;
    QTimer* m_timer;
    AudioFrameAnalyzer m_analyzer;
    PcmFrame m_pendingPcm;
    int m_pendingOffset = 0;
    quint64 m_sessionId = 0;
    quint64 m_analyzedFrames = 0;
};
}

#endif // AUDIOANALYSISWORKER_H
