#include "vlcaudiooutputadapter.h"

#include "vlcplaybackbackend.h"

VlcAudioOutputAdapter::VlcAudioOutputAdapter(
    VlcPlaybackBackend* backend,
    QObject* parent)
    : IAudioOutputBackend(parent)
    , m_backend(backend)
{
    Q_ASSERT(m_backend);
    connect(m_backend,
            &VlcPlaybackBackend::actualAudioOutputChanged,
            this,
            &IAudioOutputBackend::actualOutputChanged);
    connect(m_backend,
            &VlcPlaybackBackend::audioPlayerCreated,
            this,
            &IAudioOutputBackend::playerCreated);
}

QVector<AudioOutputDevice> VlcAudioOutputAdapter::enumerateDevices(
    QString* errorString)
{
    return m_backend->enumerateAudioOutputDevices(errorString);
}

bool VlcAudioOutputAdapter::hasActivePlayer() const
{
    return m_backend->hasActivePlayer();
}

AudioOutputKey VlcAudioOutputAdapter::actualOutput() const
{
    return m_backend->actualAudioOutput();
}

void VlcAudioOutputAdapter::setPreferredOutput(
    const AudioOutputKey& key)
{
    m_backend->setPreferredAudioOutput(key);
}

AudioOutputApplyResult VlcAudioOutputAdapter::applyToActivePlayer(
    const AudioOutputKey& key,
    QString* errorString)
{
    return m_backend->applyAudioOutputToActivePlayer(key,
                                                     errorString);
}
