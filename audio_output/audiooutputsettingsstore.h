#ifndef AUDIOOUTPUTSETTINGSSTORE_H
#define AUDIOOUTPUTSETTINGSSTORE_H

#include "audiooutputtypes.h"

#include <QString>

class AudioOutputSettingsStore
{
public:
    explicit AudioOutputSettingsStore(
        const QString& settingsPath = QString());

    AudioOutputPreference load(QString* errorString = nullptr) const;
    bool saveConfirmedSelection(const AudioOutputKey& key,
                                const QString& displayName,
                                QString* errorString = nullptr);
    bool saveAutomaticFallback(bool enabled,
                               QString* errorString = nullptr);

    QString settingsPath() const;

private:
    bool syncSettings(class QSettings& settings,
                      QString* errorString) const;

    QString m_settingsPath;
};

#endif // AUDIOOUTPUTSETTINGSSTORE_H
