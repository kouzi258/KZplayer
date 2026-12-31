#include "audiooutputsettingsstore.h"
#include "user_data/applicationpaths.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace
{
QString defaultSettingsPath()
{
    const QString directory = QtMusicPaths::writableLocation(
        QStandardPaths::AppConfigLocation);
    return QDir(directory).filePath(
        QStringLiteral("preferences.ini"));
}

QString settingsError(QSettings::Status status)
{
    switch (status)
    {
    case QSettings::AccessError:
        return QStringLiteral("无法访问音频输出偏好设置。");
    case QSettings::FormatError:
        return QStringLiteral("音频输出偏好设置格式无效。");
    case QSettings::NoError:
        break;
    }
    return {};
}
}

AudioOutputSettingsStore::AudioOutputSettingsStore(
    const QString& settingsPath)
    : m_settingsPath(settingsPath.trimmed().isEmpty()
                         ? defaultSettingsPath()
                         : settingsPath)
{
}

AudioOutputPreference AudioOutputSettingsStore::load(
    QString* errorString) const
{
    if (errorString)
    {
        errorString->clear();
    }

    QSettings settings(m_settingsPath, QSettings::IniFormat);
    AudioOutputPreference preference;
    preference.autoFallback = settings.value(
        QStringLiteral("audio/autoFallback"), false).toBool();
    preference.lastDisplayName = settings.value(
        QStringLiteral("audio/lastDisplayName")).toString();

    const bool systemDefault = settings.value(
        QStringLiteral("audio/systemDefault"), false).toBool();
    const QString moduleId = settings.value(
        QStringLiteral("audio/outputModuleId")).toString().trimmed();
    const QString deviceId = settings.value(
        QStringLiteral("audio/deviceId")).toString().trimmed();

    if (systemDefault)
    {
        preference.confirmedSelection =
            AudioOutputKey::systemDefaultKey();
    }
    else if (!moduleId.isEmpty() && !deviceId.isEmpty())
    {
        preference.confirmedSelection = {
            moduleId,
            deviceId,
            false
        };
    }

    if (settings.status() != QSettings::NoError && errorString)
    {
        *errorString = settingsError(settings.status());
    }
    return preference;
}

bool AudioOutputSettingsStore::saveConfirmedSelection(
    const AudioOutputKey& key,
    const QString& displayName,
    QString* errorString)
{
    if (!key.isValid())
    {
        if (errorString)
        {
            *errorString = QStringLiteral("音频输出设备标识无效。");
        }
        return false;
    }

    QDir().mkpath(QFileInfo(m_settingsPath).absolutePath());
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("audio/systemDefault"),
                      key.systemDefault);
    settings.setValue(QStringLiteral("audio/outputModuleId"),
                      key.systemDefault ? QString() : key.outputModuleId);
    settings.setValue(QStringLiteral("audio/deviceId"),
                      key.systemDefault ? QString() : key.deviceId);
    settings.setValue(QStringLiteral("audio/lastDisplayName"),
                      displayName);
    return syncSettings(settings, errorString);
}

bool AudioOutputSettingsStore::saveAutomaticFallback(
    bool enabled,
    QString* errorString)
{
    QDir().mkpath(QFileInfo(m_settingsPath).absolutePath());
    QSettings settings(m_settingsPath, QSettings::IniFormat);
    settings.setValue(QStringLiteral("audio/autoFallback"), enabled);
    return syncSettings(settings, errorString);
}

QString AudioOutputSettingsStore::settingsPath() const
{
    return m_settingsPath;
}

bool AudioOutputSettingsStore::syncSettings(
    QSettings& settings,
    QString* errorString) const
{
    settings.sync();
    const QString error = settingsError(settings.status());
    if (errorString)
    {
        *errorString = error;
    }
    return error.isEmpty();
}
