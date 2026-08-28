#ifndef IAUDIOOUTPUTSERVICE_H
#define IAUDIOOUTPUTSERVICE_H

#include "audio_output/audiooutputtypes.h"

#include <QMetaObject>
#include <QtPlugin>

#include <functional>

class QObject;

class IAudioOutputService
{
public:
    virtual ~IAudioOutputService() = default;

    virtual AudioOutputSnapshot audioOutputSnapshot() const = 0;
    virtual void refreshAudioOutputs() = 0;
    virtual void selectAudioOutput(const AudioOutputKey& key) = 0;
    virtual void setAutomaticFallback(bool enabled) = 0;
    virtual QMetaObject::Connection observeAudioOutput(
        QObject* context,
        std::function<void(const AudioOutputSnapshot&)> observer) = 0;
};

#define IAUDIOOUTPUTSERVICE_IID \
    "com.qtmusic.IAudioOutputService/1.0"
Q_DECLARE_INTERFACE(IAudioOutputService,
                    IAUDIOOUTPUTSERVICE_IID)

#endif // IAUDIOOUTPUTSERVICE_H
