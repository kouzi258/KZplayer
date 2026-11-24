#include "audioanalysisruntime.h"

#include "audioanalysisbus.h"
#include "audioanalysisworker.h"
#include "vlcanalysistap.h"

#include <QMetaObject>
#include <QThread>
#include <QTimer>

namespace AudioAnalysis
{
AudioAnalysisRuntime::AudioAnalysisRuntime(QObject* parent)
    : QObject(parent)
    , m_bus(new AudioAnalysisBus(this))
    , m_tap(new VlcAnalysisTap(&m_queue, this))
    , m_workerThread(new QThread(this))
    , m_worker(new AudioAnalysisWorker(&m_queue))
    , m_consumerGraceTimer(new QTimer(this))
    , m_stallWatchdog(new QTimer(this))
{
    initialize();
}

AudioAnalysisRuntime::AudioAnalysisRuntime(
    VlcAnalysisTap* tap,
    QObject* parent)
    : QObject(parent)
    , m_bus(new AudioAnalysisBus(this))
    , m_tap(tap)
    , m_workerThread(new QThread(this))
    , m_worker(new AudioAnalysisWorker(&m_queue))
    , m_consumerGraceTimer(new QTimer(this))
    , m_stallWatchdog(new QTimer(this))
{
    Q_ASSERT(m_tap);
    m_tap->setParent(this);
    initialize();
}

void AudioAnalysisRuntime::initialize()
{
    qRegisterMetaType<AudioAnalysis::Frame>();
    qRegisterMetaType<AudioAnalysis::Diagnostics>();

    m_worker->moveToThread(m_workerThread);
    connect(m_workerThread,
            &QThread::finished,
            m_worker,
            &QObject::deleteLater);
    connect(m_worker,
            &AudioAnalysisWorker::frameAnalyzed,
            this,
            &AudioAnalysisRuntime::onFrameAnalyzed);
    connect(m_worker,
            &AudioAnalysisWorker::diagnosticsChanged,
            this,
            &AudioAnalysisRuntime::onDiagnosticsChanged);
    connect(m_bus,
            &AudioAnalysisBus::consumerCountChanged,
            this,
            &AudioAnalysisRuntime::onConsumerCountChanged);
    connect(m_tap,
            &VlcAnalysisTap::unavailable,
            this,
            &AudioAnalysisRuntime::onTapUnavailable);

    m_consumerGraceTimer->setSingleShot(true);
    m_consumerGraceTimer->setInterval(2000);
    connect(m_consumerGraceTimer,
            &QTimer::timeout,
            this,
            [this]() {
        if (m_bus->consumerCount() == 0)
        {
            deactivateAnalysis();
        }
    });
    m_stallWatchdog->setInterval(400);
    m_stallWatchdog->setTimerType(Qt::CoarseTimer);
    connect(m_stallWatchdog,
            &QTimer::timeout,
            this,
            &AudioAnalysisRuntime::checkForStalledAnalysis);
    m_workerThread->setObjectName(
        QStringLiteral("QtMusicAudioAnalysis"));
    m_workerThread->start();
}

AudioAnalysisRuntime::~AudioAnalysisRuntime()
{
    shutdown();
}

AudioAnalysisBus* AudioAnalysisRuntime::bus() const
{
    return m_bus;
}

void AudioAnalysisRuntime::shutdown()
{
    if (m_shutdown)
    {
        return;
    }
    m_shutdown = true;
    m_consumerGraceTimer->stop();
    m_stallWatchdog->stop();
    deactivateAnalysis();
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            &AudioAnalysisWorker::stop,
            Qt::BlockingQueuedConnection);
        m_workerThread->quit();
        m_workerThread->wait();
    }
}

void AudioAnalysisRuntime::setMedia(
    quint64 sessionId,
    const PlayableMedia& media)
{
    if (m_shutdown || !media.isValid())
    {
        return;
    }
    if (m_mediaSessionId != sessionId
        || m_mediaUrl != media.playbackUrl)
    {
        deactivateAnalysis();
        m_mediaSessionId = sessionId;
        m_mediaUrl = media.playbackUrl;
        m_lastProducedFrames = m_queue.producedFrames();
        m_lastDroppedFrames = m_queue.droppedFrames();
        m_tapUnavailable = false;
        m_stallRecoveryAttempts = 0;
        m_lastAnalysisFrame.invalidate();
    }
    evaluateLifecycle();
}

void AudioAnalysisRuntime::invalidateSession(quint64 sessionId)
{
    if (sessionId != 0 && sessionId != m_mediaSessionId)
    {
        return;
    }
    deactivateAnalysis();
    m_mediaSessionId = 0;
    m_mediaUrl = QUrl();
    m_tapUnavailable = false;
    m_stallRecoveryAttempts = 0;
    m_lastAnalysisFrame.invalidate();
    publishAvailability(Availability::Inactive);
}

void AudioAnalysisRuntime::updatePlayback(
    const PlaybackSnapshot& snapshot)
{
    if (m_shutdown)
    {
        return;
    }
    const bool committedSeek = m_snapshot.seeking && !snapshot.seeking;
    m_snapshot = snapshot;
    if (snapshot.sessionId != m_mediaSessionId
        && snapshot.sessionId != 0)
    {
        return;
    }
    evaluateLifecycle();
    if (snapshot.seeking)
    {
        return;
    }
    if (committedSeek && m_tap->isOpen())
    {
        resynchronizeAfterSeek(snapshot.positionMs);
        return;
    }
    correctDrift();
}

void AudioAnalysisRuntime::onConsumerCountChanged(int count)
{
    if (m_shutdown)
    {
        return;
    }
    if (count > 0)
    {
        m_consumerGraceTimer->stop();
        evaluateLifecycle();
        return;
    }
    if (m_tap->isOpen())
    {
        pauseAnalysis();
        m_consumerGraceTimer->start();
    }
}

void AudioAnalysisRuntime::onFrameAnalyzed(
    const AudioAnalysis::Frame& frame)
{
    if (frame.sessionId == m_mediaSessionId
        && frame.sessionId == m_snapshot.sessionId)
    {
        m_lastAnalysisFrame.restart();
        m_stallRecoveryAttempts = 0;
        m_bus->publishFrame(frame);
    }
}

void AudioAnalysisRuntime::onDiagnosticsChanged(
    const AudioAnalysis::Diagnostics& diagnostics)
{
    if (diagnostics.sessionId == m_mediaSessionId)
    {
        Diagnostics adjusted = diagnostics;
        const quint64 producedDelta =
            diagnostics.producedFrames - m_lastProducedFrames;
        const quint64 droppedDelta =
            diagnostics.droppedFrames - m_lastDroppedFrames;
        m_lastProducedFrames = diagnostics.producedFrames;
        m_lastDroppedFrames = diagnostics.droppedFrames;
        if (producedDelta > 0
            && droppedDelta * 100 > producedDelta * 15)
        {
            adjusted.availability = Availability::Overloaded;
        }
        m_bus->publishDiagnostics(adjusted);
    }
}

void AudioAnalysisRuntime::onTapUnavailable(
    quint64 sessionId,
    const QString&)
{
    if (sessionId == m_mediaSessionId)
    {
        m_tapUnavailable = true;
        pauseAnalysis();
        publishAvailability(Availability::Unavailable);
    }
}

bool AudioAnalysisRuntime::playbackNeedsAnalysis() const
{
    return m_snapshot.status == PlaybackStatus::Playing
           || m_snapshot.status == PlaybackStatus::Buffering
           || m_snapshot.status == PlaybackStatus::Opening;
}

void AudioAnalysisRuntime::evaluateLifecycle()
{
    if (m_shutdown || m_mediaSessionId == 0
        || m_mediaUrl.isEmpty() || m_tapUnavailable)
    {
        deactivateAnalysis();
        return;
    }
    if (m_bus->consumerCount() == 0)
    {
        return;
    }
    if (playbackNeedsAnalysis())
    {
        ensureTapStarted();
        return;
    }
    if (m_snapshot.status == PlaybackStatus::Paused)
    {
        pauseAnalysis();
        return;
    }
    deactivateAnalysis();
}

bool AudioAnalysisRuntime::ensureTapStarted()
{
    if (m_tapUnavailable)
    {
        return false;
    }
    if (!m_tap->isOpen()
        || m_tap->sessionId() != m_mediaSessionId)
    {
        if (!m_tap->open(m_mediaSessionId,
                         m_mediaUrl,
                         m_snapshot.positionMs))
        {
            publishAvailability(Availability::Unavailable);
            return false;
        }
        QMetaObject::invokeMethod(
            m_worker,
            "reset",
            Qt::QueuedConnection,
            Q_ARG(quint64, m_mediaSessionId));
    }

    if (!m_tapPlaying && !m_tap->play())
    {
        publishAvailability(Availability::Unavailable);
        return false;
    }
    m_tapPlaying = true;
    if (!m_workerRunning)
    {
        m_workerRunning = true;
        QMetaObject::invokeMethod(
            m_worker,
            "start",
            Qt::QueuedConnection,
            Q_ARG(quint64, m_mediaSessionId));
    }
    armStallWatchdog();
    publishAvailability(Availability::Ready);
    return true;
}

void AudioAnalysisRuntime::restartAnalysisAt(qint64 positionMs)
{
    const bool resume = m_bus->consumerCount() > 0
                        && playbackNeedsAnalysis();
    pauseAnalysis();
    m_tap->close();
    m_tapPlaying = false;
    m_queue.clear();
    m_snapshot.positionMs = qMax<qint64>(0, positionMs);
    m_lastAnalysisFrame.restart();
    QMetaObject::invokeMethod(
        m_worker,
        "reset",
        Qt::QueuedConnection,
        Q_ARG(quint64, m_mediaSessionId));
    if (resume)
    {
        ensureTapStarted();
    }
    m_lastDriftCorrection.restart();
}

void AudioAnalysisRuntime::resynchronizeAfterSeek(
    qint64 positionMs)
{
    m_stallRecoveryAttempts = 0;
    restartAnalysisAt(positionMs);
}

void AudioAnalysisRuntime::armStallWatchdog()
{
    if (!m_lastAnalysisFrame.isValid())
    {
        m_lastAnalysisFrame.start();
    }
    if (m_stallRecoveryAttempts < 2
        && !m_stallWatchdog->isActive())
    {
        m_stallWatchdog->start();
    }
}

void AudioAnalysisRuntime::checkForStalledAnalysis()
{
    if (m_shutdown || !m_tapPlaying || !m_workerRunning
        || m_bus->consumerCount() == 0
        || !playbackNeedsAnalysis())
    {
        m_stallWatchdog->stop();
        return;
    }
    if (!m_lastAnalysisFrame.isValid()
        || m_lastAnalysisFrame.elapsed() < 1200)
    {
        return;
    }
    if (m_stallRecoveryAttempts >= 2)
    {
        m_stallWatchdog->stop();
        publishAvailability(Availability::Unavailable);
        return;
    }

    ++m_stallRecoveryAttempts;
    m_lastAnalysisFrame.restart();
    restartAnalysisAt(m_snapshot.positionMs);
}

void AudioAnalysisRuntime::pauseAnalysis()
{
    m_stallWatchdog->stop();
    if (m_tap->isOpen())
    {
        m_tap->pause();
        m_tapPlaying = false;
    }
    if (m_workerRunning)
    {
        m_workerRunning = false;
        QMetaObject::invokeMethod(
            m_worker,
            &AudioAnalysisWorker::stop,
            Qt::QueuedConnection);
    }
}

void AudioAnalysisRuntime::deactivateAnalysis()
{
    pauseAnalysis();
    m_tap->close();
    m_tapPlaying = false;
    m_queue.clear();
    m_lastAnalysisFrame.invalidate();
}

void AudioAnalysisRuntime::publishAvailability(
    Availability availability,
    qint64 driftMs)
{
    Diagnostics diagnostics;
    diagnostics.availability = availability;
    diagnostics.sessionId = m_mediaSessionId;
    diagnostics.producedFrames = m_queue.producedFrames();
    diagnostics.droppedFrames = m_queue.droppedFrames();
    diagnostics.skippedFrames = m_queue.skippedFrames();
    diagnostics.driftMs = driftMs;
    m_bus->publishDiagnostics(diagnostics);
}

void AudioAnalysisRuntime::correctDrift()
{
    if (!m_tap->isOpen() || !playbackNeedsAnalysis())
    {
        return;
    }
    if (m_lastDriftCorrection.isValid()
        && m_lastDriftCorrection.elapsed() < 1000)
    {
        return;
    }

    const qint64 tapPosition = m_tap->positionMs();
    if (tapPosition < 0)
    {
        return;
    }
    const qint64 drift =
        tapPosition - m_snapshot.positionMs;
    if (qAbs(drift) <= 400)
    {
        return;
    }

    publishAvailability(Availability::Desynchronized, drift);
    m_tap->seek(m_snapshot.positionMs);
    m_lastDriftCorrection.restart();
}
}
