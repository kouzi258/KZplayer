#ifndef PLAYBACKSESSIONRUNTIME_H
#define PLAYBACKSESSIONRUNTIME_H

#include "playbackstatestore.h"
#include <QTimer>

class PlaybackSessionRuntime final : public QObject
{
    Q_OBJECT
public:
    explicit PlaybackSessionRuntime(PlaybackCoordinator* coordinator, QObject* parent = nullptr);
    ~PlaybackSessionRuntime() override;
    bool start(const QString& path, bool readOnly, QString* error);
    PlaybackPreferences preferences() const { return m_preferences; }
    bool isWritable() const { return m_started && m_store.isWritable(); }
    bool setPreferences(const PlaybackPreferences& preferences, QString* error);
    bool flush(QString* error = nullptr);
    void shutdown();

private:
    PersistentPlaybackState capture(const PlaybackPreferences& preferences) const;
    PlaybackCoordinator* m_coordinator;
    PlaybackStateStore m_store;
    PlaybackPreferences m_preferences;
    QTimer m_checkpoint;
    QTimer m_debounce;
    bool m_started = false;
    bool m_dirty = false;
    bool m_queueDirty = true;
    bool m_savedQueue = false;
    PlaybackSnapshot m_previous;
    QString m_lastError;
};

#endif
