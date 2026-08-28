#ifndef IAUDIOOUTPUTSESSIONSWITCHER_H
#define IAUDIOOUTPUTSESSIONSWITCHER_H

#include "audiooutputtypes.h"

#include <QObject>

class IAudioOutputSessionSwitcher : public QObject
{
    Q_OBJECT

public:
    explicit IAudioOutputSessionSwitcher(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    ~IAudioOutputSessionSwitcher() override = default;

    virtual void switchOutput(quint64 transactionId,
                              const AudioOutputKey& target,
                              const AudioOutputKey& previous) = 0;
    virtual void pauseForUnavailableOutput() = 0;

signals:
    void switchCompleted(quint64 transactionId,
                         const AudioOutputKey& applied,
                         bool success,
                         const QString& errorText);
};

#endif // IAUDIOOUTPUTSESSWITCHER_H
