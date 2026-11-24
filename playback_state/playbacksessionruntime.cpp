#include "playbacksessionruntime.h"

#include <QCoreApplication>
#include <QDebug>

PlaybackSessionRuntime::PlaybackSessionRuntime(PlaybackCoordinator* coordinator, QObject* parent)
    : QObject(parent), m_coordinator(coordinator)
{
    m_checkpoint.setInterval(5000);
    m_debounce.setInterval(250);
    m_debounce.setSingleShot(true);
    const auto checkpoint = [this] {
        QString error;
        if (!flush(&error) && error != m_lastError) {
            qWarning() << "Unable to save playback state:" << error;
            m_lastError = error;
        }
    };
    connect(&m_checkpoint, &QTimer::timeout, this, checkpoint);
    connect(&m_debounce, &QTimer::timeout, this, checkpoint);
    if (qApp) connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { shutdown(); });
}

PlaybackSessionRuntime::~PlaybackSessionRuntime() { shutdown(); }

bool PlaybackSessionRuntime::start(const QString& path, bool readOnly, QString* error)
{
    if (m_started) return true;
    PersistentPlaybackState state;
    if (!m_store.open(path, readOnly, error) || !m_store.load(&m_preferences, &state, error)) return false;
    m_coordinator->setVolume(m_preferences.rememberVolume && state.exists ? state.volume : m_preferences.startupVolume);
    m_coordinator->setMuted(state.exists && state.muted);
    if (state.exists) m_coordinator->setPlaybackMode(state.mode);
    if (state.exists && m_preferences.restoreQueue && !state.items.isEmpty()) {
        if (state.currentIndex >= 0 && state.currentIndex < state.items.size())
            state.items[state.currentIndex].durationMs = state.durationMs;
        m_coordinator->restoreQueue(state.items, state.currentIndex,
            m_preferences.restorePosition ? state.positionMs : 0);
    }
    m_started = true;
    m_dirty = true;
    m_debounce.start();
    m_previous = m_coordinator->snapshot();
    connect(m_coordinator, &PlaybackCoordinator::queueSnapshotChanged, this, [this] {
        m_queueDirty = true;
        m_dirty = true;
        m_debounce.start();
    });
    connect(m_coordinator, &PlaybackCoordinator::snapshotChanged, this, [this](const PlaybackSnapshot& snapshot) {
        m_dirty = true;
        if (snapshot.volume != m_previous.volume || snapshot.muted != m_previous.muted
            || snapshot.mode != m_previous.mode || snapshot.status != m_previous.status)
            m_debounce.start();
        m_previous = snapshot;
    });
    if (m_store.isWritable()) m_checkpoint.start();
    // The paused queue is already visible. Only explicit opt-in starts media resolution.
    if (m_preferences.restoreQueue && m_preferences.autoPlay && state.wasPlaying && !state.items.isEmpty()) {
        const auto revision = m_coordinator->snapshot().controlRevision;
        QTimer::singleShot(0, this, [this, revision] {
            if (m_started && m_preferences.restoreQueue && m_preferences.autoPlay
                && m_coordinator->snapshot().controlRevision == revision) m_coordinator->play();
        });
    }
    return true;
}

bool PlaybackSessionRuntime::setPreferences(const PlaybackPreferences& preferences, QString* error)
{
    if (!isWritable()) {
        if (error) *error = QStringLiteral("播放偏好不可写入，请检查数据目录或只读恢复状态。");
        return false;
    }
    if (!m_store.savePreferencesAndSession(preferences, capture(preferences), error)) return false;
    m_preferences = preferences;
    m_preferences.startupVolume = qBound(0, m_preferences.startupVolume, 100);
    m_dirty = false;
    m_queueDirty = false;
    m_savedQueue = true;
    return true;
}

PersistentPlaybackState PlaybackSessionRuntime::capture(const PlaybackPreferences& preferences) const
{
    const auto snapshot = m_coordinator->snapshot();
    const auto queue = m_coordinator->queueSnapshot();
    PersistentPlaybackState state;
    state.items = preferences.restoreQueue ? queue.items : QVector<PlaybackQueueItem>{};
    state.currentIndex = preferences.restoreQueue ? queue.currentIndex : -1;
    state.durationMs = preferences.restoreQueue ? snapshot.durationMs : 0;
    state.positionMs = preferences.restoreQueue && preferences.restorePosition
        && snapshot.status != PlaybackStatus::Ended ? snapshot.positionMs : 0;
    state.volume = snapshot.volume;
    state.muted = snapshot.muted;
    state.mode = snapshot.mode;
    state.wasPlaying = preferences.restoreQueue && m_coordinator->isPlaybackRequested()
        && snapshot.status != PlaybackStatus::Ended && snapshot.status != PlaybackStatus::Failed;
    return state;
}

bool PlaybackSessionRuntime::flush(QString* error)
{
    if (error) error->clear();
    if (!m_started || !m_store.isWritable() || !m_dirty) return true;
    if (!m_store.saveSession(capture(m_preferences), m_queueDirty || !m_savedQueue, error)) return false;
    m_dirty = false;
    m_queueDirty = false;
    m_savedQueue = true;
    m_lastError.clear();
    return true;
}

void PlaybackSessionRuntime::shutdown()
{
    if (!m_started) return;
    m_checkpoint.stop();
    m_debounce.stop();
    QString error;
    if (!flush(&error)) qWarning() << "Unable to save final playback state:" << error;
    disconnect(m_coordinator, nullptr, this, nullptr);
    m_started = false;
}
