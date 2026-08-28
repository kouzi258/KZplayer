#ifndef PLAYBACKAUDIOOUTPUTSESSIONSWITCHER_H
#define PLAYBACKAUDIOOUTPUTSESSIONSWITCHER_H

#include "iaudiooutputbackend.h"
#include "iaudiooutputsessionswitcher.h"

class PlaybackCoordinator;

class PlaybackAudioOutputSessionSwitcher final
    : public IAudioOutputSessionSwitcher
{
    Q_OBJECT

public:
    PlaybackAudioOutputSessionSwitcher(
        PlaybackCoordinator* coordinator,
        IAudioOutputBackend* backend,
        QObject* parent = nullptr);

    void switchOutput(quint64 transactionId,
                      const AudioOutputKey& target,
                      const AudioOutputKey& previous) override;
    void pauseForUnavailableOutput() override;

private slots:
    void onReopenCompleted(quint64 transactionId,
                           bool success,
                           bool cancelled,
                           const QString& errorText);

private:
    void finish(bool success,
                const AudioOutputKey& applied,
                const QString& errorText);

    PlaybackCoordinator* m_coordinator;
    IAudioOutputBackend* m_backend;
    quint64 m_transactionId = 0;
    AudioOutputKey m_target;
    AudioOutputKey m_previous;
    QString m_originalError;
    bool m_rollingBack = false;
};

#endif // PLAYBACKAUDIOOUTPUTSESSIONSWITCHER_H
