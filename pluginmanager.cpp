#include "pluginmanager.h"
#include "interface/IPlaybackRate.h"
#include "interface/IHostMusicCommands.h"
#include "interface/IHostAssistantChat.h"
#include "interface/IMvLibraryService.h"

#include "interface/IPluginWidget.h"
#include "interface/IPlaybackBoundary.h"
#include "interface/IHostCapabilityProvider.h"
#include "interface/ILanLibraryService.h"
#include "interface/IAccountSessionService.h"
#include "interface/IUserDataSyncService.h"
#include "interface/IServerAdministrationService.h"
#include "interface/IMusicUploadService.h"
#include "interface/IMusicTagService.h"
#include "interface/PluginCapabilities.h"
#include "plugincorepaths.h"
#include "plugindependencyresolver.h"

#include <QDir>
#include <QDebug>
#include <QFileInfo>
#include <QPluginLoader>
#include <QTimer>

#include <chrono>
#include <future>
#include <utility>

namespace {
// During boot only repaint the splash. Dispatching events here could enter
// the host or its plugins before they have finished initialization.
template <typename Task, typename Checkpoint>
auto prepareAtStartup(Task task, const Checkpoint& repaint)
{
    auto pending = std::async(std::move(task));
    while (pending.wait_for(std::chrono::milliseconds(16)) == std::future_status::timeout)
        repaint();
    return pending.get();
}

const char* lifecycleStateName(PluginLifecycleState state)
{
    switch (state) {
    case PluginLifecycleState::Discovered: return "Discovered";
    case PluginLifecycleState::Loaded: return "Loaded";
    case PluginLifecycleState::Initialized: return "Initialized";
    case PluginLifecycleState::Starting: return "Starting";
    case PluginLifecycleState::Started: return "Started";
    case PluginLifecycleState::Staging: return "Staging";
    case PluginLifecycleState::Quiescing: return "Quiescing";
    case PluginLifecycleState::Stopping: return "Stopping";
    case PluginLifecycleState::Stopped: return "Stopped";
    case PluginLifecycleState::Unloading: return "Unloading";
    case PluginLifecycleState::RollingBack: return "RollingBack";
    case PluginLifecycleState::Failed: return "Failed";
    case PluginLifecycleState::Disabled: return "Disabled";
    }
    return "Unknown";
}
}

PluginManager::PluginManager(QObject* parent)
    : QObject(parent)
    , m_core(nullptr)
    , m_loadCache(PluginCorePaths::pluginCacheDirectory())
    , m_persistentState(PluginCorePaths::pluginStateFilePath())
    , m_watcher(new PluginHotReloadWatcher(this))
    , m_autoLoadEnabled(true)
    , m_hotReloadEnabled(true)
    , m_supervisor(new PluginLifecycleSupervisor({}, this))
{
    connect(m_supervisor, &PluginLifecycleSupervisor::transactionCompleted,
            this, &PluginManager::finishReload);
    connect(m_supervisor, &PluginLifecycleSupervisor::transitionRecorded, this,
            [this](const PluginLifecycleTransition& transition) {
        const auto tx = m_transactions.value(transition.pluginId);
        if (tx) tx->state = transition.nextState;
        if (transition.role == PluginLifecycleRole::Active
            && transition.nextState == PluginLifecycleState::Quiescing)
            m_capabilityRegistry.deactivateGeneration(transition.pluginId, transition.generation);
        qInfo().noquote() << "Plugin lifecycle" << transition.pluginId
                          << "transaction" << transition.transactionId
                          << "generation" << transition.generation
                          << (transition.role == PluginLifecycleRole::Active ? "active" : "candidate")
                          << lifecycleStateName(transition.previousState) << "->"
                          << lifecycleStateName(transition.nextState);
        emit pluginDiagnosticsChanged(transition.pluginId);
    });
    connect(m_watcher, &PluginHotReloadWatcher::pluginFileChanged, this, &PluginManager::onPluginFileChanged);
    connect(m_watcher, &PluginHotReloadWatcher::pluginDirectoryChanged, this, &PluginManager::onPluginDirectoryChanged);
    m_activationOverrides = m_persistentState.activationOverrides();
}

PluginManager::~PluginManager()
{
    shutdownTransactions();
    unloadAll();
    for (const auto& record : m_plugins) {
        if (record.loader) {
            record.loader->setLoadHints(record.loader->loadHints() | QLibrary::PreventUnloadHint);
            record.loader->setParent(nullptr);
        }
    }
}

QPluginLoader* PluginManager::createLoader(const QString& filePath)
{
    // QPluginLoader defaults to PreventUnloadHint. Once a filename has
    // attached the shared library, clearing the hints can leave it pinned.
    auto* loader = new QPluginLoader(this);
    loader->setLoadHints(QLibrary::LoadHints{});
    loader->setFileName(filePath);
    return loader;
}

void PluginManager::setCorePlugin(IBasePlugin* core)
{
    m_core = core;
    const QString hostId = QStringLiteral("qt_music.host");
    m_capabilityRegistry.removeGeneration(hostId, 0);
    QList<PluginCapabilityProvision> provisions;
    if (core && core->hostMediaActions())
        provisions.append({PluginCapabilities::HostMediaActions, QVersionNumber(1, 0, 0)});
    auto* provider = dynamic_cast<IHostCapabilityProvider*>(core);
    if (provider && provider->hostCapability(PluginCapabilities::PhonePlayback))
        provisions.append({PluginCapabilities::PhonePlayback, QVersionNumber(1, 0, 0)});
    if (provider && qobject_cast<IPlaybackRate*>(provider->hostCapability(PluginCapabilities::PlaybackRate)))
        provisions.append({PluginCapabilities::PlaybackRate, QVersionNumber(1, 0, 0)});
    if (provider && qobject_cast<IPlaybackBoundary*>(provider->hostCapability(PluginCapabilities::PlaybackBoundary)))
        provisions.append({PluginCapabilities::PlaybackBoundary, QVersionNumber(1, 0, 0)});
    if (provider && qobject_cast<IMvLibraryService*>(provider->hostCapability(PluginCapabilities::MvLibrary)))
        provisions.append({PluginCapabilities::MvLibrary, QVersionNumber(1, 1, 0)});
    if (provider && qobject_cast<IHostAssistantChat*>(provider->hostCapability(PluginCapabilities::AssistantChat)))
        provisions.append({PluginCapabilities::AssistantChat, QVersionNumber(1, 0, 0)});
    if (provider && provider->hostCapability(PluginCapabilities::AssistantVoice))
        provisions.append({PluginCapabilities::AssistantVoice, QVersionNumber(1, 0, 0)});
    if (provider && qobject_cast<IHostMusicCommands*>(provider->hostCapability(PluginCapabilities::MusicCommands)))
        provisions.append({PluginCapabilities::MusicCommands, QVersionNumber(1, 0, 0)});
    if (provider && qobject_cast<IServerAdministrationService*>(
            provider->hostCapability(PluginCapabilities::ServerAdministration)))
        provisions.append({PluginCapabilities::ServerAdministration,
                           QVersionNumber(1, 1, 0)});
    if (provider && qobject_cast<IMusicUploadService*>(
            provider->hostCapability(PluginCapabilities::MusicUpload)))
        provisions.append({PluginCapabilities::MusicUpload,
                           QVersionNumber(1, 0, 0)});
    if (provider && qobject_cast<IMusicTagService*>(
            provider->hostCapability(PluginCapabilities::MusicTags)))
        provisions.append({PluginCapabilities::MusicTags,
                           QVersionNumber(1, 0, 0)});
    if (provider && qobject_cast<ILanLibraryService*>(provider->hostCapability(PluginCapabilities::LanLibrary)))
        provisions.append({PluginCapabilities::LanLibrary, QVersionNumber(2, 0, 0)});
    if (provider && qobject_cast<IAccountSessionService*>(
            provider->hostCapability(PluginCapabilities::AccountSession)))
        provisions.append({PluginCapabilities::AccountSession, QVersionNumber(1, 1, 0)});
    if (provider && qobject_cast<IUserDataSyncService*>(
            provider->hostCapability(PluginCapabilities::UserDataSync)))
        provisions.append({PluginCapabilities::UserDataSync, QVersionNumber(1, 1, 0)});
    if (!provisions.isEmpty()) {
        m_capabilityRegistry.stageGeneration(hostId, 0, provisions);
        m_capabilityRegistry.commitGeneration(hostId, 0);
    }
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

QObject* PluginManager::pluginCapability(const QString& capability, const QString& versionRange) const
{
    const auto resolved = m_capabilityRegistry.resolve({capability, versionRange, true});
    if (!resolved.resolved || m_transactions.contains(resolved.provider.providerId)) return nullptr;
    const auto record = m_plugins.constFind(resolved.provider.providerId);
    if (record == m_plugins.cend() || record->state != PluginState::Started
        || record->artifact.generation != resolved.provider.generation) return nullptr;
    return record->instance.data();
}

IPluginWidget* PluginManager::pluginWidget(const QString& pluginId) const
{
    const PluginRecord record = m_plugins.value(pluginId);
    if (!record.loader)
    {
        return nullptr;
    }

    return qobject_cast<IPluginWidget*>(record.instance.data());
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

void PluginManager::autoLoad(const std::function<void(int, int)>& progress)
{
    if (!m_autoLoadEnabled)
    {
        return;
    }

    // Discovery only reads metadata, using a private reader and directory
    // snapshot. Dependency resolution and all plugin code stay on this thread.
    const auto discovered = progress
        ? prepareAtStartup([reader = m_metadataReader, dirs = m_pluginDirectories] {
              return reader.discover(dirs);
          }, [&] { progress(0, 0); })
        : discoverPlugins();
    const QList<PluginMetadata> plugins = sortedByDependencies(discovered);
    int index = 0;
    for (const PluginMetadata& metadata : plugins)
    {
        ++index;
        std::function<void()> checkpoint;
        if (progress) {
            checkpoint = [&]{ progress(index, static_cast<int>(plugins.size())); };
            checkpoint();
        }
        rememberDiscovered(metadata);
        const PluginRecord record = m_knownRecords.value(metadata.id);

        if (record.state == PluginState::Disabled)
        {
            continue;
        }

        QString error;
        loadPluginImpl(metadata.filePath, &error, checkpoint);
    }
}

bool PluginManager::loadPlugin(const QString& filePath, QString* errorString)
{
    return loadPluginImpl(filePath,errorString,{});
}

bool PluginManager::loadPluginImpl(const QString& filePath, QString* errorString,
                                   const std::function<void()>& checkpoint)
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

    const auto generation = m_nextGeneration++;
    PluginLoadArtifact artifact;
    if (checkpoint && QFileInfo(path).size() >= 4*1024*1024) {
        // A plugin can embed tens of MB of artwork. Only stage the file here.
        auto result = prepareAtStartup(
            [cache = m_loadCache, path, id = metadata.id, generation] {
                QString error;
                auto snapshot = cache.stage(path, id, generation, &error);
                return std::make_pair(std::move(snapshot), std::move(error));
            }, checkpoint);
        artifact = std::move(result.first);
        if (errorString && !result.second.isEmpty()) *errorString = result.second;
        checkpoint();
    } else {
        artifact = m_loadCache.stage(path,metadata.id,generation,errorString);
    }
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

    PluginRecord validation;
    validation.dependencies = metadata.dependencies;
    validation.requirements = metadata.requirements;
    if (!requirementsSatisfied(validation, errorString)) {
        m_loadCache.removeIfCached(loaderPath);
        rememberFailure(metadata, errorString ? *errorString : QString());
        return false;
    }

    auto* loader = createLoader(loaderPath);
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
    // Runtime strings may point at QStringLiteral storage inside the DLL.
    metadata.name.detach();
    metadata.version.detach();
    metadata.description.detach();
    metadata.author.detach();
    for (auto& dependency : metadata.dependencies) dependency.detach();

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
        PluginRecord failed;
        failed.id = metadata.id;
        failed.artifact = artifact;
        failed.loader = loader;
        failed.instance = instance;
        failed.plugin = plugin;
        failed.state = PluginState::Loaded;
        if (!disposeGeneration(failed, nullptr)) m_retainedGenerations.append(failed);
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
    record.requirements = metadata.requirements;
    record.provisions = metadata.providedCapabilities;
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
    record.instance = instance;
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
    if (m_transactions.contains(pluginId)) {
        if (errorString) *errorString = tr("Plugin upgrade is in progress.");
        return false;
    }
    if (!m_plugins.contains(pluginId))
    {
        if (errorString) *errorString = tr("Plugin is not loaded: %1").arg(pluginId);
        return false;
    }

    PluginRecord& record = m_plugins[pluginId];
    if (record.cleaned) {
        if (errorString) *errorString = tr("Plugin has been cleaned up; unload it before loading again.");
        return false;
    }
    if (record.state == PluginState::Started)
    {
        return true;
    }
    if (!requirementsSatisfied(record, errorString))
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
    if (!record.provisions.isEmpty()) {
        m_capabilityRegistry.stageGeneration(pluginId, record.artifact.generation, record.provisions);
        // A stopped generation is already committed but unavailable. Starting
        // it again must restore its capability bindings, not stage it again.
        if (!m_capabilityRegistry.commitGeneration(pluginId, record.artifact.generation))
            m_capabilityRegistry.restoreGeneration(pluginId, record.artifact.generation);
    }
    setRecordState(pluginId, PluginState::Started);
    emit activeToolProviderChanged(pluginId, record.instance.data());
    emit pluginStarted(pluginId);
    return true;
}

bool PluginManager::stopPlugin(const QString& pluginId, QString* errorString)
{
    if (m_transactions.contains(pluginId)) {
        if (errorString) *errorString = tr("Plugin upgrade is in progress.");
        return false;
    }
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
    emit activeToolProviderChanged(pluginId, nullptr);
    emit pluginAboutToStop(pluginId);
    if (record.plugin && !record.plugin->stopPlugin())
    {
        record.errorString = tr("Plugin stop failed: %1").arg(record.name);
        if (errorString) *errorString = record.errorString;
        m_capabilityRegistry.deactivateGeneration(pluginId, record.artifact.generation);
        setRecordState(pluginId, PluginState::Failed);
        return false;
    }

    m_capabilityRegistry.deactivateGeneration(pluginId, record.artifact.generation);
    setRecordState(pluginId, PluginState::Stopped);
    emit pluginStopped(pluginId);
    return true;
}

bool PluginManager::unloadPlugin(const QString& pluginId, QString* errorString, bool force)
{
    if (m_transactions.contains(pluginId)) {
        if (errorString) *errorString = tr("Plugin upgrade is in progress.");
        return false;
    }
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

    emit activeToolProviderChanged(pluginId, nullptr);
    emit pluginAboutToUnload(pluginId);
    PluginRecord record = m_plugins.value(pluginId);
    if (!disposeGeneration(record, errorString)) {
        m_plugins[pluginId] = record;
        m_plugins[pluginId].errorString = errorString ? *errorString : tr("DLL retained after cleanup failure.");
        m_capabilityRegistry.deactivateGeneration(pluginId, record.artifact.generation);
        setRecordState(pluginId, PluginState::Failed);
        return false;
    }
    m_plugins.remove(pluginId);
    m_pathToId.remove(record.filePath);
    refreshWatcher();
    m_capabilityRegistry.removeGeneration(pluginId, record.artifact.generation);
    record.artifact = {};
    record.state = PluginState::Stopped;
    m_knownRecords.insert(pluginId, record);
    emit pluginUnloaded(pluginId);
    emit pluginStateChanged(pluginId, record.state);
    return true;
}

bool PluginManager::reloadPlugin(const QString& pluginId, QString* errorString)
{
    return requestReload(pluginId, errorString);
}

bool PluginManager::enablePlugin(const QString& pluginId, QString* errorString)
{
    if (m_transactions.contains(pluginId)) {
        if (errorString) *errorString = tr("Plugin upgrade is in progress.");
        return false;
    }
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
    if (!m_transactions.isEmpty()) return;
    QStringList ids = m_plugins.keys();
    while (!ids.isEmpty())
    {
        bool unloadedAny = false;
        for (const QString& id : ids)
        {
            if (!hasLoadedDependents(id))
            {
                QString error;
                unloadedAny = unloadPlugin(id, &error, true) || unloadedAny;
            }
        }
        if (!unloadedAny)
        {
            const QString id = ids.first();
            QString error;
            if (!unloadPlugin(id, &error, true)) break;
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

    if (m_scheduledReloads.contains(pluginId)) return;
    m_scheduledReloads.insert(pluginId);
    QTimer::singleShot(500, this, [this, pluginId]() {
        m_scheduledReloads.remove(pluginId);
        if (!m_hotReloadEnabled) return;
        QString error;
        enqueueReload(pluginId, true, &error);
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
            if (m_plugins.contains(metadata.id)) onPluginFileChanged(metadata.filePath);
            else loadPlugin(metadata.filePath, &error);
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
        if (!dependency.trimmed().isEmpty()
            && (!m_plugins.contains(dependency.trimmed())
                || m_plugins.value(dependency.trimmed()).state != PluginState::Started))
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
        QStringList dependencies = record.dependencies;
        for (const auto& requirement : record.requirements) {
            const auto resolution = m_capabilityRegistry.resolve(requirement);
            if (resolution.resolved && resolution.provider.providerId != record.id)
                dependencies.append(resolution.provider.providerId);
        }
        dependencies.removeDuplicates();
        dependenciesByPlugin.insert(record.id, dependencies);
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
    info.transactionPending = m_transactions.contains(record.id);
    info.rollbackDiagnostic = m_rollbackDiagnostics.value(record.id);
    info.failedSourceDigest = m_failedDigests.value(record.id);
    const auto startedProviders = m_capabilityRegistry.startedProviders();
    for (const auto& provision : record.provisions) {
        bool published = false;
        for (const auto& provider : startedProviders) {
            if (provider.providerId == record.id && provider.generation == record.artifact.generation
                && provider.capabilityId == provision.capabilityId) published = true;
        }
        info.providedCapabilities.append(QStringLiteral("%1@%2 [%3]")
            .arg(provision.capabilityId, provision.version.toString(),
                 published ? QStringLiteral("Started") : QStringLiteral("unpublished")));
    }
    for (const auto& requirement : record.requirements) {
        const auto resolution = m_capabilityRegistry.resolve(requirement);
        const QString target = resolution.resolved
            ? QStringLiteral("%1@%2 (generation %3)")
                .arg(resolution.provider.providerId, resolution.provider.version.toString())
                .arg(resolution.provider.generation)
            : resolution.diagnostic;
        info.resolvedCapabilities.append(QStringLiteral("%1 %2 [%3] -> %4")
            .arg(requirement.capabilityId, requirement.versionRange,
                 requirement.required ? QStringLiteral("required") : QStringLiteral("optional"), target));
    }
    if (info.transactionPending) info.lifecycleState = m_transactions.value(record.id)->state;
    else if (record.state == PluginState::Started) info.lifecycleState = PluginLifecycleState::Started;
    else if (record.state == PluginState::Failed) info.lifecycleState = PluginLifecycleState::Failed;
    else if (record.state == PluginState::Stopped) info.lifecycleState = PluginLifecycleState::Stopped;
    else if (record.state == PluginState::Disabled) info.lifecycleState = PluginLifecycleState::Disabled;
    else if (record.state == PluginState::Loaded) info.lifecycleState = PluginLifecycleState::Loaded;
    else if (record.state == PluginState::Initialized) info.lifecycleState = PluginLifecycleState::Initialized;
    return info;
}

QList<PluginManager::PluginMetadata> PluginManager::sortedByDependencies(const QList<PluginMetadata>& plugins) const
{
    PluginCapabilityRegistry available = m_capabilityRegistry;
    for (const auto& record : m_plugins) {
        if (record.state != PluginState::Started) continue;
        const QString identity = QStringLiteral("plugin.identity/%1").arg(record.id);
        available.stageGeneration(identity, 0, {{identity, QVersionNumber(0, 0, 0)}});
        available.commitGeneration(identity, 0);
    }
    const auto plan = PluginDependencyResolver::buildPlan(plugins, available);
    QList<PluginMetadata> result;
    for (const auto& id : plan.startOrder) {
        for (const auto& metadata : plugins)
            if (metadata.id == id) { result.append(metadata); break; }
    }
    return result;
}

bool PluginManager::isPluginEnabled(const QString& pluginId, bool defaultEnabled) const
{
    const auto it = m_activationOverrides.constFind(pluginId);
    return it == m_activationOverrides.cend() ? defaultEnabled : it.value();
}

void PluginManager::rememberDiscovered(const PluginMetadata& metadata)
{
    if (m_plugins.contains(metadata.id)) return;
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
