#ifndef VLCPLAYBACKBACKEND_H
#define VLCPLAYBACKBACKEND_H

#include "playbackbackend.h"
#include "interface/IPlaybackRate.h"
#include "audio_output/audiooutputtypes.h"

class QTimer;
struct VlcEventSnapshot;

class VlcPlaybackBackend final : public IPlaybackBackend, public IPlaybackRate
{
    Q_OBJECT
    Q_INTERFACES(IPlaybackRate)

public:
    explicit VlcPlaybackBackend(QObject* parent = nullptr);
    ~VlcPlaybackBackend() override;

    bool open(quint64 sessionId,
              const PlayableMedia& media) override;
    void play() override;
    void pause() override;
    void stop() override;
    void seek(qint64 positionMs) override;
    void setVolume(int volume) override;
    double playbackRate() const override;
    bool setPlaybackRate(double rate) override;
    void setMuted(bool muted) override;

    QVector<AudioOutputDevice> enumerateAudioOutputDevices(
        QString* errorString = nullptr) const;
    bool hasActivePlayer() const;
    AudioOutputKey actualAudioOutput() const;
    void setPreferredAudioOutput(const AudioOutputKey& key);
    AudioOutputApplyResult applyAudioOutputToActivePlayer(
        const AudioOutputKey& key,
        QString* errorString = nullptr);

signals:
    void actualAudioOutputChanged(const AudioOutputKey& key);
    void audioPlayerCreated();

private:
    void onTimer();
    void consumeEventSnapshot(
        const VlcEventSnapshot& snapshot);
    void releasePlayer();
    void samplePositionAndDuration();
    void pollFallback();
    void publishPosition(qint64 positionMs);
    void publishDuration(qint64 durationMs);
    void publishBuffering(int percent);
    void publishEnded();
    void publishState(PlaybackBackendState state);
    void publishError(const QString& message,
                      bool recoverable = true);
    AudioOutputKey resolveAudioOutputKey(
        const QString& deviceId) const;
    void publishActualAudioOutput(const QString& deviceId);

    class Impl;
    Impl* d;
};

#endif // VLCPLAYBACKBACKEND_H
