#include "audioanalysisworker.h"

#include "pcmframequeue.h"

#include <QTimer>
#include <algorithm>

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
    m_pendingPcm.sampleCount = 0;
    m_pendingOffset = 0;
}

void AudioAnalysisWorker::reset(quint64 sessionId)
{
    m_timer->stop();
    m_sessionId = sessionId;
    m_analyzedFrames = 0;
    m_analyzer.reset();
    m_pendingPcm.sampleCount = 0;
    m_pendingOffset = 0;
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

    PcmFrame newest;
    if (m_queue->tryPopNewest(&newest) && newest.sessionId == m_sessionId)
    {
        m_pendingPcm = newest;
        m_pendingOffset = 0;
    }
    const int available = qMin(m_pendingPcm.sampleCount, PcmSampleCapacity)-m_pendingOffset;
    if (m_pendingPcm.sessionId != m_sessionId || available <= 0
        || m_pendingPcm.channels <= 0 || m_pendingPcm.sampleRate <= 0)
    {
        return;
    }

    // VLC can deliver ~93 ms per FLAC callback. Sampling only its first FFT
    // window silently discarded late drum attacks and reduced analysis to 11 Hz.
    // Retain that block and advance through it once per 33 ms tick: still one
    // FFT per tick, bounded storage, and replace it when newer audio arrives.
    PcmFrame pcmFrame;
    pcmFrame.sessionId = m_sessionId;
    pcmFrame.channels = m_pendingPcm.channels;
    pcmFrame.sampleRate = m_pendingPcm.sampleRate;
    pcmFrame.presentationTimestampMs = m_pendingPcm.presentationTimestampMs
        + qint64(m_pendingOffset / pcmFrame.channels)*1000/pcmFrame.sampleRate;
    pcmFrame.sampleCount = qMin(1024*pcmFrame.channels,available);
    std::copy_n(m_pendingPcm.samples.begin()+m_pendingOffset,
                pcmFrame.sampleCount,pcmFrame.samples.begin());
    m_pendingOffset += qMax(1,pcmFrame.sampleRate*33/1000)*pcmFrame.channels;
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
