#include "pluginmanager.h"

#include "interface/IPluginWidget.h"
#include "plugincorepaths.h"
#include "plugindependencyresolver.h"

#include <QDir>
#include <QFileInfo>
#include <QPluginLoader>
#include <QTimer>

PluginManager::PluginManager(QObject* parent)
    : QObject(parent)
    , m_core(nullptr)
    , m_loadCache(PluginCorePaths::pluginCacheDirectory())
    , m_persistentState(PluginCorePaths::pluginStateFilePath())
    , m_watcher(new PluginHotReloadWatcher(this))
    , m_autoLoadEnabled(true)
    , m_hotReloadEnabled(true)
{
    connect(m_watcher, &PluginHotReloadWatcher::pluginFileChanged, this, &PluginManager::onPluginFileChanged);
    connect(m_watcher, &PluginHotReloadWatcher::pluginDirectoryChanged, this, &PluginManager::onPluginDirectoryChanged);
    m_activationOverrides = m_persistentState.activationOverrides();
}

PluginManager::~PluginManager()
{
    unloadAll();
}

void PluginManager::setCorePlugin(IBasePlugin* core)
{
    m_core = core;
}

IBasePlugin* PluginManager::corePlugin() const
{
    return m_core;
}

void PluginManager::setPluginDirectories(const QStringList& directories)
{
    m_pluginDirectories.clear();
    for (const QString& directory : directories)
    {
        addPluginDirectory(directory);
    }
    refreshWatcher();
}

QStringList PluginManager::pluginDirectories() const
{
    return m_pluginDirectories;
}

void PluginManager::addPluginDirectory(const QString& directory)
{
    const QString path = normalizePath(directory);
    if (path.isEmpty() || m_pluginDirectories.contains(path))
    {
        return;
    }

    QDir().mkpath(path);
    m_pluginDirectories.append(path);
    refreshWatcher();
}

void PluginManager::setAutoLoadEnabled(bool enabled)
{
    m_autoLoadEnabled = enabled;
}

bool PluginManager::isAutoLoadEnabled() const
{
    return m_autoLoadEnabled;
}

void PluginManager::setHotReloadEnabled(bool enabled)
{
    m_hotReloadEnabled = enabled;
    refreshWatcher();
}

bool PluginManager::isHotReloadEnabled() const
{
    return m_hotReloadEnabled;
}

QStringList PluginManager::pluginFileNameFilters() const
{
    return m_metadataReader.fileNameFilters();
}

QList<PluginManager::PluginInfo> PluginManager::loadedPlugins() const
{
    QList<PluginInfo> result;
    for (const PluginRecord& record : m_plugins)
    {
        result.append(toPluginInfo(record));
    }
    return result;
}

QList<PluginManager::PluginInfo> PluginManager::knownPlugins() const
{
    QList<PluginInfo> result;
    for (const PluginRecord& record : m_knownRecords)
    {
        result.append(toPluginInfo(record));
    }
    return result;
}

QStringList PluginManager::loadedPluginIds() const
{
    return m_plugins.keys();
}

QStringList PluginManager::disabledPluginIds() const
{
    QStringList result;
    for (const PluginRecord& record : m_knownRecords)
    {
        if (!isPluginEnabled(record.id, record.defaultEnabled))
        {
            result.append(record.id);
        }
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

QString PluginManager::pluginIdForCapability(const QString& capability) const
{
    const QString requested = capability.trimmed();
    if (requested.isEmpty())
    {
        return {};
    }

    QStringList pluginIds = m_knownRecords.keys();
    pluginIds.sort(Qt::CaseInsensitive);

    for (const QString& pluginId : pluginIds)
    {
        const PluginRecord record = m_knownRecords.value(pluginId);
        if (record.capabilities.contains(requested)
            && m_plugins.value(pluginId).state == PluginState::Started)
        {
            return pluginId;
        }
    }
    for (const QString& pluginId : pluginIds)
    {
        if (m_knownRecords.value(pluginId).capabilities.contains(requested))
        {
            return pluginId;
        }
    }
    return {};
}

PluginManager::PluginInfo PluginManager::pluginInfo(const QString& pluginId) const
{
    return toPluginInfo(pluginRecord(pluginId));
}

IPluginWidget* PluginManager::pluginWidget(const QString& pluginId) const
{
    const PluginRecord record = m_plugins.value(pluginId);
    if (!record.loader)
    {
        return nullptr;
    }

    QObject* instance = record.loader->instance();
    return qobject_cast<IPluginWidget*>(instance);
}

PluginManager::PluginRecord PluginManager::pluginRecord(const QString& pluginId) const
{
    return m_plugins.value(pluginId, m_knownRecords.value(pluginId));
}

QList<PluginManager::PluginMetadata> PluginManager::discoverPlugins() const
{
    return m_metadataReader.discover(m_pluginDirectories);
}

PluginManager::PluginMetadata PluginManager::readPluginMetadata(const QString& filePath) const
{
    return m_metadataReader.read(filePath);
}

void PluginManager::autoLoad()
{
    if (!m_autoLoadEnabled)
    {
        return;
    }

    const QList<PluginMetadata> plugins = sortedByDependencies(discoverPlugins());
    for (const PluginMetadata& metadata : plugins)
    {
        rememberDiscovered(metadata);
        const PluginRecord record = m_knownRecords.value(metadata.id);

        if (record.state == PluginState::Disabled)
        {
            continue;
        }

        QString error;
        loadPlugin(metadata.filePath, &error);
    }
}

bool PluginManager::loadPlugin(const QString& filePath, QString* errorString)
{
    PluginMetadata metadata = readPluginMetadata(filePath);
    const QString path = metadata.filePath;
    if (!metadata.valid)
    {
        const QString error = tr("Invalid plugin library: %1").arg(filePath);
        if (errorString) *errorString = error;
        rememberFailure(metadata, error);
        emit pluginLoadFailed(filePath, error);
        return false;
    }

    if (!isPluginEnabled(metadata.id, metadata.defaultEnabled))
    {
        const QString error = tr("Plugin is disabled: %1").arg(metadata.id);
        if (errorString) *errorString = error;
        rememberDiscovered(metadata);
        return false;
    }

    if (m_plugins.contains(metadata.id) || m_pathToId.contains(path))
    {
        return true;
    }

    if (!dependenciesSatisfied(metadata.dependencies, errorString))
    {
        rememberFailure(metadata, errorString ? *errorString : QString());
        emit pluginLoadFailed(path, errorString ? *errorString : QString());
        return false;
    }

    const PluginLoadArtifact artifact = m_loadCache.stage(
        path, metadata.id, m_nextGeneration++, errorString);
    const QString loaderPath = artifact.cachedPath;
    if (loaderPath.isEmpty())
    {
        rememberFailure(metadata, errorString ? *errorString : QString());
        emit pluginLoadFailed(path, errorString ? *errorString : QString());
        return false;
    }

    // Validate the exact snapshot that will be loaded, not the mutable source.
    PluginMetadata stagedMetadata = readPluginMetadata(loaderPath);
    if (!stagedMetadata.valid || stagedMetadata.id != metadata.id
        || !isPluginEnabled(stagedMetadata.id, stagedMetadata.defaultEnabled)
        || !dependenciesSatisfied(stagedMetadata.dependencies, errorString))
    {
        const QString error = tr("Staged plugin metadata is invalid or incompatible: %1")
                                  .arg(metadata.id);
        if (errorString) *errorString = error;
        rememberFailure(metadata, error);
        emit pluginLoadFailed(path, error);
        m_loadCache.removeIfCached(loaderPath);
        return false;
    }
    stagedMetadata.filePath = path;
    metadata = stagedMetadata;

    auto* loader = new QPluginLoader(loaderPath, this);
    QObject* instance = loader->instance();
    if (!instance)
    {
        const QString error = loader->errorString();
        if (errorString) *errorString = error;
        rememberFailure(metadata, error);
        emit pluginLoadFailed(path, error);
        loader->deleteLater();
        m_loadCache.removeIfCached(loaderPath);
        return false;
    }

    auto* plugin = qobject_cast<IBasePlugin*>(instance);
    if (!plugin)
    {
        const QString error = tr("Plugin does not implement IBasePlugin: %1").arg(path);
        if (errorString) *errorString = error;
        rememberFailure(metadata, error);
        emit pluginLoadFailed(path, error);
        loader->unload();
        loader->deleteLater();
        m_loadCache.removeIfCached(loaderPath);
        return false;
    }

    metadata.name = plugin->name().isEmpty() ? metadata.name : plugin->name();
    metadata.version = plugin->version().isEmpty() ? metadata.version : plugin->version();
    metadata.description = plugin->description().isEmpty() ? metadata.description : plugin->description();
    metadata.author = plugin->author().isEmpty() ? metadata.author : plugin->author();
    if (metadata.dependencies.isEmpty())
    {
        metadata.dependencies = plugin->dependencies();
    }

    if (!dependenciesSatisfied(metadata.dependencies, errorString))
    {
        const QString error = errorString ? *errorString : tr("Plugin dependencies are not satisfied: %1").arg(metadata.id);
        rememberFailure(metadata, error);
        emit pluginLoadFailed(path, error);
        loader->unload();
        loader->deleteLater();
        m_loadCache.removeIfCached(loaderPath);
        return false;
    }

    plugin->setCore(m_core);
    if (!plugin->initialize())
    {
        const QString error = tr("Plugin initialize failed: %1").arg(metadata.name);
        if (errorString) *errorString = error;
        rememberFailure(metadata, error);
        emit pluginLoadFailed(path, error);
        loader->unload();
        loader->deleteLater();
        m_loadCache.removeIfCached(loaderPath);
        return false;
    }

    PluginRecord record;
    record.id = metadata.id;
    record.filePath = path;
    record.artifact = artifact;
    record.name = metadata.name;
    record.version = metadata.version;
    record.description = metadata.description;
    record.author = metadata.author;
    record.dependencies = metadata.dependencies;
    record.capabilities = metadata.capabilities;
    record.metadataWarnings = metadata.warnings;
    record.navigationPlacement = metadata.navigationPlacement;
    record.defaultEnabled = metadata.defaultEnabled;
    record.requiresSession = metadata.requiresSession;
    record.discoveredAt = m_knownRecords.value(metadata.id).discoveredAt;
    if (!record.discoveredAt.isValid())
    {
        record.discoveredAt = QDateTime::currentDateTime();
    }
    record.loadedAt = QDateTime::currentDateTime();
    record.plugin = plugin;
    record.loader = loader;
    record.state = PluginState::Initialized;

    m_plugins.insert(record.id, record);
    m_knownRecords.insert(record.id, record);
    m_pathToId.insert(path, record.id);
    refreshWatcher();
    emit pluginLoaded(record.id);
    emit pluginStateChanged(record.id, record.state);

    if (!startPlugin(record.id, errorString))
    {
        unloadPlugin(record.id, nullptr, true);
        return false;
    }
    return true;
}

bool PluginManager::startPlugin(const QString& pluginId, QString* errorString)
{
    if (!m_plugins.contains(pluginId))
    {
        if (errorString) *errorString = tr("Plugin is not loaded: %1").arg(pluginId);
        return false;
    }

    PluginRecord& record = m_plugins[pluginId];
    if (record.state == PluginState::Started)
    {
        return true;
    }
    if (!dependenciesSatisfied(record.dependencies, errorString))
    {
        record.errorString = errorString ? *errorString : QString();
        setRecordState(pluginId, PluginState::Failed);
        return false;
    }
    if (!record.plugin || !record.plugin->startPlugin())
    {
        record.errorString = tr("Plugin start failed: %1").arg(record.name);
        if (errorString) *errorString = record.errorString;
        setRecordState(pluginId, PluginState::Failed);
        return false;
    }

    record.startedAt = QDateTime::currentDateTime();
    setRecordState(pluginId, PluginState::Started);
    emit pluginStarted(pluginId);
    return true;
}

bool PluginManager::stopPlugin(const QString& pluginId, QString* errorString)
{
    if (!m_plugins.contains(pluginId))
    {
        if (errorString) *errorString = tr("Plugin is not loaded: %1").arg(pluginId);
        return false;
    }

    QStringList dependents;
    if (hasLoadedDependents(pluginId, &dependents))
    {
        if (errorString) *errorString = tr("Plugin is required by: %1").arg(dependents.join(", "));
        return false;
    }

    PluginRecord& record = m_plugins[pluginId];
    if (record.state != PluginState::Started)
    {
        return true;
    }
    emit pluginAboutToStop(pluginId);
    if (record.plugin && !record.plugin->stopPlugin())
    {
        record.errorString = tr("Plugin stop failed: %1").arg(record.name);
        if (errorString) *errorString = record.errorString;
        setRecordState(pluginId, PluginState::Failed);
        return false;
    }

    setRecordState(pluginId, PluginState::Stopped);
    emit pluginStopped(pluginId);
    return true;
}

bool PluginManager::unloadPlugin(const QString& pluginId, QString* errorString, bool force)
{
    if (!m_plugins.contains(pluginId))
    {
        if (errorString) *errorString = tr("Plugin is not loaded: %1").arg(pluginId);
        return false;
    }

    QStringList dependents;
    if (!force && hasLoadedDependents(pluginId, &dependents))
    {
        if (errorString) *errorString = tr("Plugin is required by: %1").arg(dependents.join(", "));
        return false;
    }

    emit pluginAboutToUnload(pluginId);
    PluginRecord record = m_plugins.take(pluginId);
    m_pathToId.remove(record.filePath);
    refreshWatcher();

    if (record.plugin)
    {
        if (record.state == PluginState::Started)
        {
            emit pluginAboutToStop(pluginId);
            record.plugin->stopPlugin();
            emit pluginStopped(pluginId);
        }
        record.plugin->cleanup();
    }

    bool unloaded = true;
    if (record.loader)
    {
        const QString loadedFile = record.loader->fileName();
        unloaded = record.loader->unload();
        if (!unloaded && errorString)
        {
            *errorString = record.loader->errorString();
        }
        record.loader->deleteLater();
        m_loadCache.removeIfCached(loadedFile);
    }

    record.plugin = nullptr;
    record.loader = nullptr;
    record.artifact = {};
    record.state = unloaded ? PluginState::Stopped : PluginState::Failed;
    m_knownRecords.insert(pluginId, record);
    emit pluginUnloaded(pluginId);
    emit pluginStateChanged(pluginId, record.state);
    return unloaded;
}

bool PluginManager::reloadPlugin(const QString& pluginId, QString* errorString)
{
    const PluginRecord record = pluginRecord(pluginId);
    if (record.id.isEmpty() || record.filePath.isEmpty())
    {
        if (errorString) *errorString = tr("Plugin is unknown: %1").arg(pluginId);
        return false;
    }

    const QStringList dependents = loadedDependentsRecursive(pluginId);
    QList<PluginRecord> dependentRecords;
    if (!dependents.isEmpty())
    {
        for (const QString& dependentId : dependents)
        {
            dependentRecords.append(pluginRecord(dependentId));
            unloadPlugin(dependentId, nullptr, true);
        }
    }

    if (m_plugins.contains(pluginId) && !unloadPlugin(pluginId, errorString, true))
    {
        return false;
    }

    const bool ok = loadPlugin(record.filePath, errorString);
    if (ok)
    {
        for (auto it = dependentRecords.crbegin(); it != dependentRecords.crend(); ++it)
        {
            QString dependentError;
            loadPlugin(it->filePath, &dependentError);
        }
        emit pluginReloaded(pluginId);
    }
    return ok;
}

bool PluginManager::enablePlugin(const QString& pluginId, QString* errorString)
{
    PluginRecord record = m_knownRecords.value(pluginId);
    if (record.id.isEmpty() || record.filePath.isEmpty())
    {
        if (errorString) *errorString = tr("Plugin is unknown: %1").arg(pluginId);
        return false;
    }

    m_activationOverrides.insert(pluginId, true);
    saveActivationOverrides();
    record.state = PluginState::Discovered;
    record.errorString.clear();
    m_knownRecords.insert(pluginId, record);
    emit pluginEnabled(pluginId);
    emit pluginStateChanged(pluginId, PluginState::Discovered);

    if (m_plugins.contains(pluginId))
    {
        return startPlugin(pluginId, errorString);
    }
    return loadPlugin(record.filePath, errorString);
}

bool PluginManager::disablePlugin(const QString& pluginId, QString* errorString)
{
    if (m_plugins.contains(pluginId) && !unloadPlugin(pluginId, errorString, false))
    {
        return false;
    }
    m_activationOverrides.insert(pluginId, false);
    saveActivationOverrides();
    PluginRecord record = m_knownRecords.value(pluginId);
    record.id = pluginId;
    record.state = PluginState::Disabled;
    m_knownRecords.insert(pluginId, record);
    emit pluginDisabled(pluginId);
    emit pluginStateChanged(pluginId, PluginState::Disabled);
    return true;
}

void PluginManager::unloadAll()
{
    QStringList ids = m_plugins.keys();
    while (!ids.isEmpty())
    {
        bool unloadedAny = false;
        for (const QString& id : ids)
        {
            if (!hasLoadedDependents(id))
            {
                QString error;
                unloadPlugin(id, &error, true);
                unloadedAny = true;
            }
        }
        if (!unloadedAny)
        {
            const QString id = ids.first();
            QString error;
            unloadPlugin(id, &error, true);
        }
        ids = m_plugins.keys();
    }
}

void PluginManager::onPluginFileChanged(const QString& path)
{
    if (!m_hotReloadEnabled)
    {
        return;
    }

    const QString normalized = normalizePath(path);
    const QString pluginId = m_pathToId.value(normalized);
    if (pluginId.isEmpty())
    {
        refreshWatcher();
        return;
    }

    QTimer::singleShot(500, this, [this, pluginId]() {
        QString error;
        reloadPlugin(pluginId, &error);
        refreshWatcher();
    });
}

void PluginManager::onPluginDirectoryChanged(const QString& path)
{
    if (!m_hotReloadEnabled || !m_autoLoadEnabled)
    {
        return;
    }

    QTimer::singleShot(500, this, [this, path]() {
        const QList<PluginMetadata> plugins = m_metadataReader.discover(QStringList{path});
        for (const PluginMetadata& metadata : plugins)
        {
            rememberDiscovered(metadata);
            if (!isPluginEnabled(metadata.id, metadata.defaultEnabled))
            {
                continue;
            }
            QString error;
            loadPlugin(metadata.filePath, &error);
        }
        refreshWatcher();
    });
}

QString PluginManager::normalizePath(const QString& path) const
{
    if (path.trimmed().isEmpty())
    {
        return {};
    }
    return QFileInfo(path).absoluteFilePath();
}

void PluginManager::refreshWatcher()
{
    if (!m_watcher)
    {
        return;
    }

    QStringList loadedPluginFiles;
    for (const PluginRecord& record : m_plugins)
    {
        loadedPluginFiles.append(record.filePath);
    }
    m_watcher->setWatchedPaths(m_hotReloadEnabled, m_pluginDirectories, loadedPluginFiles);
}

bool PluginManager::dependenciesSatisfied(const QStringList& dependencies, QString* errorString) const
{
    for (const QString& dependency : dependencies)
    {
        if (!dependency.trimmed().isEmpty() && !m_plugins.contains(dependency.trimmed()))
        {
            if (errorString) *errorString = tr("Missing dependency: %1").arg(dependency);
            return false;
        }
    }
    return true;
}

bool PluginManager::hasLoadedDependents(const QString& pluginId, QStringList* dependents) const
{
    QHash<QString, QStringList> dependenciesByPlugin;
    for (const PluginRecord& record : m_plugins)
    {
        dependenciesByPlugin.insert(record.id, record.dependencies);
    }
    return PluginDependencyResolver::hasDependents(pluginId, dependenciesByPlugin, dependents);
}

QStringList PluginManager::loadedDependentsRecursive(const QString& pluginId) const
{
    QHash<QString, QStringList> dependenciesByPlugin;
    for (const PluginRecord& record : m_plugins)
    {
        dependenciesByPlugin.insert(record.id, record.dependencies);
    }
    return PluginDependencyResolver::dependentsRecursive(pluginId, dependenciesByPlugin);
}

void PluginManager::rememberFailure(const PluginMetadata& metadata, const QString& errorString)
{
    PluginRecord record = m_knownRecords.value(metadata.id);
    record.id = metadata.id;
    record.filePath = metadata.filePath;
    record.name = metadata.name;
    record.version = metadata.version;
    record.description = metadata.description;
    record.author = metadata.author;
    record.dependencies = metadata.dependencies;
    record.capabilities = metadata.capabilities;
    record.metadataWarnings = metadata.warnings;
    record.navigationPlacement = metadata.navigationPlacement;
    record.defaultEnabled = metadata.defaultEnabled;
    record.requiresSession = metadata.requiresSession;
    record.errorString = errorString;
    record.state = isPluginEnabled(metadata.id, metadata.defaultEnabled)
        ? PluginState::Failed
        : PluginState::Disabled;
    m_knownRecords.insert(record.id, record);
    emit pluginStateChanged(record.id, record.state);
}

void PluginManager::setRecordState(const QString& pluginId, PluginState state)
{
    if (m_plugins.contains(pluginId))
    {
        m_plugins[pluginId].state = state;
        m_knownRecords.insert(pluginId, m_plugins.value(pluginId));
    }
    else if (m_knownRecords.contains(pluginId))
    {
        m_knownRecords[pluginId].state = state;
    }
    emit pluginStateChanged(pluginId, state);
}

PluginManager::PluginInfo PluginManager::toPluginInfo(const PluginRecord& record) const
{
    PluginInfo info;
    info.id = record.id;
    info.filePath = record.filePath;
    info.name = record.name;
    info.version = record.version;
    info.description = record.description;
    info.author = record.author;
    info.dependencies = record.dependencies;
    info.capabilities = record.capabilities;
    info.metadataWarnings = record.metadataWarnings;
    info.navigationPlacement = record.navigationPlacement;
    info.defaultEnabled = record.defaultEnabled;
    info.requiresSession = record.requiresSession;
    info.enabled = isPluginEnabled(record.id, record.defaultEnabled);
    info.errorString = record.errorString;
    info.discoveredAt = record.discoveredAt;
    info.loadedAt = record.loadedAt;
    info.startedAt = record.startedAt;
    info.state = record.state;
    info.activeGeneration = record.artifact.generation;
    info.sourceDigest = record.artifact.sourceDigest;
    return info;
}

QList<PluginManager::PluginMetadata> PluginManager::sortedByDependencies(const QList<PluginMetadata>& plugins) const
{
    QSet<QString> available;
    for (auto it = m_plugins.keyBegin(); it != m_plugins.keyEnd(); ++it)
    {
        available.insert(*it);
    }
    return PluginDependencyResolver::sortForLoad(plugins, available);
}

bool PluginManager::isPluginEnabled(const QString& pluginId, bool defaultEnabled) const
{
    const auto it = m_activationOverrides.constFind(pluginId);
    return it == m_activationOverrides.cend() ? defaultEnabled : it.value();
}

void PluginManager::rememberDiscovered(const PluginMetadata& metadata)
{
    const bool loaded = m_plugins.contains(metadata.id);
    PluginRecord record = loaded
        ? m_plugins.value(metadata.id)
        : m_knownRecords.value(metadata.id);
    record.id = metadata.id;
    record.filePath = metadata.filePath;
    record.name = metadata.name;
    record.version = metadata.version;
    record.description = metadata.description;
    record.author = metadata.author;
    record.dependencies = metadata.dependencies;
    record.capabilities = metadata.capabilities;
    record.metadataWarnings = metadata.warnings;
    record.navigationPlacement = metadata.navigationPlacement;
    record.defaultEnabled = metadata.defaultEnabled;
    record.requiresSession = metadata.requiresSession;
    record.errorString.clear();
    if (!record.discoveredAt.isValid())
    {
        record.discoveredAt = QDateTime::currentDateTime();
    }
    if (!loaded)
    {
        record.state = isPluginEnabled(metadata.id, metadata.defaultEnabled)
            ? PluginState::Discovered
            : PluginState::Disabled;
    }
    else
    {
        m_plugins.insert(record.id, record);
    }
    m_knownRecords.insert(record.id, record);
    emit pluginDiscovered(record.id);
    emit pluginStateChanged(record.id, record.state);
}

void PluginManager::saveActivationOverrides()
{
    m_persistentState.saveActivationOverrides(m_activationOverrides);
}
