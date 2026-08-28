#ifndef IAUDIOOUTPUTBACKEND_H
#define IAUDIOOUTPUTBACKEND_H

#include "audiooutputtypes.h"

#include <QObject>

class IAudioOutputBackend : public QObject
{
    Q_OBJECT

public:
    explicit IAudioOutputBackend(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    ~IAudioOutputBackend() override = default;

    virtual QVector<AudioOutputDevice> enumerateDevices(
        QString* errorString = nullptr) = 0;
    virtual bool hasActivePlayer() const = 0;
    virtual AudioOutputKey actualOutput() const = 0;
    virtual void setPreferredOutput(const AudioOutputKey& key) = 0;
    virtual AudioOutputApplyResult applyToActivePlayer(
        const AudioOutputKey& key,
        QString* errorString = nullptr) = 0;

signals:
    void actualOutputChanged(const AudioOutputKey& key);
    void playerCreated();
};

#endif // IAUDIOOUTPUTBACKEND_H
