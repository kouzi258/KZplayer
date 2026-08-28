#ifndef PLAYBACKBACKEND_H
#define PLAYBACKBACKEND_H

#include "playablemedia.h"

#include <QMetaType>
#include <QObject>
#include <QString>

enum class PlaybackBackendState
{
    Idle,
    Opening,
    Buffering,
    Playing,
    Paused,
    Stopped,
    Ended,
    Failed
};

struct PlaybackBackendError
{
    QString message;
    bool recoverable = true;
};

Q_DECLARE_METATYPE(PlaybackBackendState)
Q_DECLARE_METATYPE(PlaybackBackendError)

class IPlaybackBackend : public QObject
{
    Q_OBJECT

public:
    explicit IPlaybackBackend(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    ~IPlaybackBackend() override = default;

    virtual bool open(quint64 sessionId,
                      const PlayableMedia& media) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void stop() = 0;
    virtual void seek(qint64 positionMs) = 0;
    virtual void setVolume(int volume) = 0;
    virtual void setMuted(bool muted) = 0;

signals:
    void stateChanged(quint64 sessionId,
                      PlaybackBackendState state);
    void positionChanged(quint64 sessionId,
                         qint64 positionMs);
    void durationChanged(quint64 sessionId,
                         qint64 durationMs);
    void bufferingChanged(quint64 sessionId,
                          int percent);
    void mediaEnded(quint64 sessionId);
    void errorOccurred(quint64 sessionId,
                       const PlaybackBackendError& error);
};

#endif // PLAYBACKBACKEND_H
