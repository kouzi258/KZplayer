#include "audioanalysisworker.h"

#include "pcmframequeue.h"

#include <QTimer>

namespace AudioAnalysis
{
AudioAnalysisWorker::AudioAnalysisWorker(PcmFrameQueue* queue)
    : m_queue(queue)
    , m_timer(new QTimer(this))
{
    m_timer->setInterval(33);
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer,
            &QTimer::timeout,
            this,
            &AudioAnalysisWorker::processNewestFrame);
}

void AudioAnalysisWorker::start(quint64 sessionId)
{
    if (m_sessionId != sessionId)
    {
        reset(sessionId);
    }
    if (!m_timer->isActive())
    {
        m_timer->start();
    }
}

void AudioAnalysisWorker::stop()
{
    m_timer->stop();
}

void AudioAnalysisWorker::reset(quint64 sessionId)
{
    m_timer->stop();
    m_sessionId = sessionId;
    m_analyzedFrames = 0;
    m_analyzer.reset();
    if (m_queue)
    {
        m_queue->clear();
    }
}

void AudioAnalysisWorker::processNewestFrame()
{
    if (!m_queue || m_sessionId == 0)
    {
        return;
    }

    PcmFrame pcmFrame;
    if (!m_queue->tryPopNewest(&pcmFrame)
        || pcmFrame.sessionId != m_sessionId)
    {
        return;
    }

    const Frame frame = m_analyzer.analyze(pcmFrame);
    ++m_analyzedFrames;
    emit frameAnalyzed(frame);

    if (m_analyzedFrames % 30 == 0)
    {
        Diagnostics diagnostics;
        diagnostics.availability = Availability::Ready;
        diagnostics.sessionId = m_sessionId;
        diagnostics.producedFrames =
            m_queue->producedFrames();
        diagnostics.analyzedFrames = m_analyzedFrames;
        diagnostics.droppedFrames =
            m_queue->droppedFrames();
        diagnostics.skippedFrames =
            m_queue->skippedFrames();
        emit diagnosticsChanged(diagnostics);
    }
}
}
