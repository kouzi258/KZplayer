#ifndef PLAYBACKSTATESTORE_H
#define PLAYBACKSTATESTORE_H

#include "playbackcoordinator.h"
#include <QSqlDatabase>

struct PlaybackPreferences
{
    bool rememberVolume = true;
    int startupVolume = 20;
    bool restoreQueue = true;
    bool restorePosition = true;
    bool autoPlay = false;
};

struct PersistentPlaybackState
{
    bool exists = false;
    QVector<PlaybackQueueItem> items;
    int currentIndex = -1;
    qint64 positionMs = 0;
    qint64 durationMs = 0;
    int volume = 20;
    bool muted = false;
    PlaybackMode mode = PlaybackMode::Random;
    bool wasPlaying = false;
};

class PlaybackStateStore final
{
public:
    ~PlaybackStateStore();
    bool open(const QString& path, bool readOnly, QString* error);
    bool load(PlaybackPreferences* preferences, PersistentPlaybackState* state, QString* error);
    bool savePreferences(const PlaybackPreferences& preferences, QString* error);
    bool saveSession(const PersistentPlaybackState& state, bool includeQueue, QString* error);
    bool savePreferencesAndSession(const PlaybackPreferences& preferences,
                                   const PersistentPlaybackState& state, QString* error);
    bool isWritable() const { return m_ready && m_database.isOpen() && !m_readOnly; }

private:
    void close();
    QSqlDatabase m_database;
    QString m_connectionName;
    bool m_readOnly = false;
    bool m_ready = false;
};

#endif
