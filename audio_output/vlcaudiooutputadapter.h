#ifndef VLCAUDIOOUTPUTADAPTER_H
#define VLCAUDIOOUTPUTADAPTER_H

#include "iaudiooutputbackend.h"

class VlcPlaybackBackend;

class VlcAudioOutputAdapter final : public IAudioOutputBackend
{
    Q_OBJECT

public:
    explicit VlcAudioOutputAdapter(VlcPlaybackBackend* backend,
                                   QObject* parent = nullptr);

    QVector<AudioOutputDevice> enumerateDevices(
        QString* errorString = nullptr) override;
    bool hasActivePlayer() const override;
    AudioOutputKey actualOutput() const override;
    void setPreferredOutput(const AudioOutputKey& key) override;
    AudioOutputApplyResult applyToActivePlayer(
        const AudioOutputKey& key,
        QString* errorString = nullptr) override;

private:
    VlcPlaybackBackend* m_backend;
};

#endif // VLCAUDIOOUTPUTADAPTER_H
