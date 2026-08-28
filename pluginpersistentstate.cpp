#include "pluginpersistentstate.h"

#include <QSettings>

PluginPersistentState::PluginPersistentState(const QString& filePath)
    : m_filePath(filePath)
{
}

void PluginPersistentState::setFilePath(const QString& filePath)
{
    m_filePath = filePath;
}

QString PluginPersistentState::filePath() const
{
    return m_filePath;
}

QHash<QString, bool> PluginPersistentState::activationOverrides() const
{
    QHash<QString, bool> result;
    if (m_filePath.trimmed().isEmpty())
    {
        return result;
    }

    QSettings settings(m_filePath, QSettings::IniFormat);
    const QStringList enabled = settings.value(QStringLiteral("plugins/enabled")).toStringList();
    for (const QString& pluginId : enabled)
    {
        const QString id = pluginId.trimmed();
        if (!id.isEmpty())
        {
            result.insert(id, true);
        }
    }

    // Keep compatibility with the previous one-sided disabled list.
    const QStringList disabled = settings.value(QStringLiteral("plugins/disabled")).toStringList();
    for (const QString& pluginId : disabled)
    {
        const QString id = pluginId.trimmed();
        if (!id.isEmpty())
        {
            result.insert(id, false);
        }
    }
    return result;
}

void PluginPersistentState::saveActivationOverrides(const QHash<QString, bool>& overrides) const
{
    if (m_filePath.trimmed().isEmpty())
    {
        return;
    }

    QSettings settings(m_filePath, QSettings::IniFormat);
    QStringList enabled;
    QStringList disabled;
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it)
    {
        (it.value() ? enabled : disabled).append(it.key());
    }
    enabled.sort(Qt::CaseInsensitive);
    disabled.sort(Qt::CaseInsensitive);
    settings.setValue(QStringLiteral("plugins/enabled"), enabled);
    settings.setValue(QStringLiteral("plugins/disabled"), disabled);
    settings.sync();
}
