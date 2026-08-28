#include "pluginhotreloadwatcher.h"

#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>

PluginHotReloadWatcher::PluginHotReloadWatcher(QObject* parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
    , m_hotReloadEnabled(true)
{
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &PluginHotReloadWatcher::pluginFileChanged);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &PluginHotReloadWatcher::pluginDirectoryChanged);
}

void PluginHotReloadWatcher::setHotReloadEnabled(bool enabled)
{
    if (m_hotReloadEnabled == enabled)
    {
        return;
    }

    m_hotReloadEnabled = enabled;
    refresh();
}

bool PluginHotReloadWatcher::isHotReloadEnabled() const
{
    return m_hotReloadEnabled;
}

void PluginHotReloadWatcher::setPluginDirectories(const QStringList& directories)
{
    m_pluginDirectories = normalizedUniquePaths(directories);
    refresh();
}

QStringList PluginHotReloadWatcher::pluginDirectories() const
{
    return m_pluginDirectories;
}

void PluginHotReloadWatcher::setLoadedPluginFiles(const QStringList& files)
{
    m_loadedPluginFiles = normalizedUniquePaths(files);
    refresh();
}

QStringList PluginHotReloadWatcher::loadedPluginFiles() const
{
    return m_loadedPluginFiles;
}

void PluginHotReloadWatcher::setWatchedPaths(bool hotReloadEnabled,
                                             const QStringList& pluginDirectories,
                                             const QStringList& loadedPluginFiles)
{
    m_hotReloadEnabled = hotReloadEnabled;
    m_pluginDirectories = normalizedUniquePaths(pluginDirectories);
    m_loadedPluginFiles = normalizedUniquePaths(loadedPluginFiles);
    refresh();
}

void PluginHotReloadWatcher::refresh()
{
    const QStringList watchedFiles = m_watcher->files();
    if (!watchedFiles.isEmpty())
    {
        m_watcher->removePaths(watchedFiles);
    }

    const QStringList watchedDirectories = m_watcher->directories();
    if (!watchedDirectories.isEmpty())
    {
        m_watcher->removePaths(watchedDirectories);
    }

    if (!m_hotReloadEnabled)
    {
        return;
    }

    for (const QString& directory : m_pluginDirectories)
    {
        if (QDir(directory).exists())
        {
            m_watcher->addPath(directory);
        }
    }

    for (const QString& file : m_loadedPluginFiles)
    {
        if (QFileInfo::exists(file))
        {
            m_watcher->addPath(file);
        }
    }
}

QStringList PluginHotReloadWatcher::normalizedUniquePaths(const QStringList& paths)
{
    QStringList result;
    for (const QString& path : paths)
    {
        const QString normalized = QFileInfo(path).absoluteFilePath();
        if (!path.trimmed().isEmpty() && !result.contains(normalized))
        {
            result.append(normalized);
        }
    }
    return result;
}
