#include "pluginconfigmanager.h"
#include "pluginvaluecopy.h"

#include "plugincorepaths.h"

#include <QSet>
#include <QSettings>

#include <algorithm>

BasicConfigManager::BasicConfigManager(QObject* parent)
    : QObject(parent)
    , m_hotReloadEnabled(false)
{
    m_filePath = PluginCorePaths::pluginConfigFilePath();
}

QVariant BasicConfigManager::get(const QString& key, const QVariant& defaultValue) const
{
    return m_values.value(scopedKey(key), defaultValue);
}

void BasicConfigManager::set(const QString& key, const QVariant& value)
{
    const auto fullKey = PluginValueCopy::string(scopedKey(key));
    const auto owned = PluginValueCopy::variant(value);
    m_values.insert(fullKey, owned);
    notifyWatchers(fullKey, owned);
}

void BasicConfigManager::setMultiple(const QVariantMap& map)
{
    for (auto it = map.begin(); it != map.end(); ++it)
    {
        set(it.key(), it.value());
    }
}

QVariantMap BasicConfigManager::getAll() const
{
    return m_values;
}

bool BasicConfigManager::contains(const QString& key) const
{
    return m_values.contains(scopedKey(key));
}

void BasicConfigManager::remove(const QString& key)
{
    m_values.remove(scopedKey(key));
}

void BasicConfigManager::clear()
{
    m_values.clear();
}

bool BasicConfigManager::load(const QString& filePath)
{
    if (!filePath.isEmpty())
    {
        m_filePath = PluginValueCopy::string(filePath);
    }

    QSettings settings(m_filePath, QSettings::IniFormat);
    m_values.clear();
    const QStringList keys = settings.allKeys();
    for (const QString& key : keys)
    {
        m_values.insert(key, settings.value(key));
    }
    return true;
}

bool BasicConfigManager::save(const QString& filePath)
{
    if (!filePath.isEmpty())
    {
        m_filePath = PluginValueCopy::string(filePath);
    }

    QSettings settings(m_filePath, QSettings::IniFormat);
    settings.clear();
    for (auto it = m_values.begin(); it != m_values.end(); ++it)
    {
        settings.setValue(it.key(), it.value());
    }
    settings.sync();
    return settings.status() == QSettings::NoError;
}

bool BasicConfigManager::reload()
{
    return load(m_filePath);
}

void BasicConfigManager::setHotReloadEnabled(bool enabled)
{
    m_hotReloadEnabled = enabled;
}

bool BasicConfigManager::isHotReloadEnabled() const
{
    return m_hotReloadEnabled;
}

void BasicConfigManager::watch(const QString& key, std::function<void(const QVariant&)> callback)
{
    m_watchers.insert(PluginValueCopy::string(scopedKey(key)), std::move(callback));
}

void BasicConfigManager::unwatch(const QString& key)
{
    m_watchers.remove(scopedKey(key));
}

void BasicConfigManager::beginGroup(const QString& group)
{
    if (!group.trimmed().isEmpty())
    {
        m_groupStack.append(QStringView(group).trimmed().toString());
    }
}

void BasicConfigManager::endGroup()
{
    if (!m_groupStack.isEmpty())
    {
        m_groupStack.removeLast();
    }
}

QString BasicConfigManager::currentGroup() const
{
    return m_groupStack.join('/');
}

QStringList BasicConfigManager::allKeys() const
{
    return m_values.keys();
}

QString BasicConfigManager::getConfigFilePath() const
{
    return m_filePath;
}

QList<ConfigItem> BasicConfigManager::getConfigItems() const
{
    return m_items;
}

void BasicConfigManager::addConfigItem(const ConfigItem& item)
{
    m_items.append({PluginValueCopy::string(item.key), PluginValueCopy::string(item.group),
                    PluginValueCopy::variant(item.value), PluginValueCopy::string(item.description),
                    PluginValueCopy::string(item.type), PluginValueCopy::strings(item.arrayElementTypes)});
    set(item.group.isEmpty() ? item.key : item.group + "/" + item.key, item.value);
}

void BasicConfigManager::updateConfigItem(const ConfigItem& item)
{
    deleteConfigItem(item.key);
    addConfigItem(item);
}

void BasicConfigManager::deleteConfigItem(const QString& key)
{
    m_items.erase(std::remove_if(m_items.begin(), m_items.end(), [key](const ConfigItem& item) {
        return item.key == key;
    }), m_items.end());
    remove(key);
}

void BasicConfigManager::deleteGroup(const QString& group)
{
    const QString prefix = group + "/";
    for (const QString& key : m_values.keys())
    {
        if (key.startsWith(prefix))
        {
            m_values.remove(key);
        }
    }
}

void BasicConfigManager::renameGroup(const QString& oldGroup, const QString& newGroup)
{
    const QString oldPrefix = oldGroup + "/";
    QVariantMap renamed;
    for (auto it = m_values.begin(); it != m_values.end(); ++it)
    {
        if (it.key().startsWith(oldPrefix))
        {
            renamed.insert(newGroup + "/" + it.key().mid(oldPrefix.size()), it.value());
        }
    }
    deleteGroup(oldGroup);
    for (auto it = renamed.begin(); it != renamed.end(); ++it)
    {
        m_values.insert(it.key(), it.value());
    }
}

QStringList BasicConfigManager::groups() const
{
    QSet<QString> result;
    for (const QString& key : m_values.keys())
    {
        const int slashIndex = key.indexOf('/');
        if (slashIndex > 0)
        {
            result.insert(key.left(slashIndex));
        }
    }
    QStringList groups;
    for (const QString& group : result)
    {
        groups.append(group);
    }
    return groups;
}

QString BasicConfigManager::scopedKey(const QString& key) const
{
    if (m_groupStack.isEmpty() || key.contains('/'))
    {
        return key;
    }
    return currentGroup() + "/" + key;
}

void BasicConfigManager::notifyWatchers(const QString& key, const QVariant& value)
{
    const auto watcher = m_watchers.value(key);
    if (watcher)
    {
        watcher(value);
    }
}
