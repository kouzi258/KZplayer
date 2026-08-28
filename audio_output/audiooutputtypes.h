#ifndef AUDIOOUTPUTTYPES_H
#define AUDIOOUTPUTTYPES_H

#include <QMetaType>
#include <QHashFunctions>
#include <QString>
#include <QVector>

struct AudioOutputKey
{
    QString outputModuleId;
    QString deviceId;
    bool systemDefault = false;

    static AudioOutputKey systemDefaultKey()
    {
        AudioOutputKey key;
        key.systemDefault = true;
        return key;
    }

    bool isValid() const
    {
        return systemDefault
               || (!outputModuleId.trimmed().isEmpty()
                   && !deviceId.trimmed().isEmpty());
    }

    bool operator==(const AudioOutputKey& other) const
    {
        if (systemDefault || other.systemDefault)
        {
            return systemDefault == other.systemDefault;
        }
        return outputModuleId == other.outputModuleId
               && deviceId == other.deviceId;
    }

    bool operator!=(const AudioOutputKey& other) const
    {
        return !(*this == other);
    }
};

inline size_t qHash(const AudioOutputKey& key,
                    size_t seed = 0) noexcept
{
    if (key.systemDefault)
    {
        return qHash(QStringLiteral("audio-output:system-default"),
                     seed);
    }
    return qHashMulti(seed, key.outputModuleId, key.deviceId);
}

struct AudioOutputDevice
{
    AudioOutputKey key;
    QString displayName;
    QString moduleDisplayName;
    bool available = true;
};

enum class AudioOutputState
{
    Idle,
    Refreshing,
    Ready,
    Applying,
    Unavailable,
    NoDevice,
    Failed
};

enum class AudioOutputApplyResult
{
    Rejected,
    Pending,
    Confirmed
};

struct AudioOutputSnapshot
{
    AudioOutputState state = AudioOutputState::Idle;
    QVector<AudioOutputDevice> devices;
    AudioOutputKey desired;
    AudioOutputKey applied;
    QString errorText;
    bool autoFallback = false;
    bool catalogStale = false;
    quint64 revision = 0;
};

struct AudioOutputPreference
{
    AudioOutputKey confirmedSelection;
    QString lastDisplayName;
    bool autoFallback = false;
};

Q_DECLARE_METATYPE(AudioOutputKey)
Q_DECLARE_METATYPE(AudioOutputDevice)
Q_DECLARE_METATYPE(AudioOutputState)
Q_DECLARE_METATYPE(AudioOutputSnapshot)

#endif // AUDIOOUTPUTTYPES_H
