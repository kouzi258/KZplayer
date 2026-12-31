#ifndef PLUGINMANAGER_H
#define PLUGINMANAGER_H

#include "interface/IBasePlugin.h"
#include "pluginhotreloadwatcher.h"
#include "pluginloadcache.h"
#include "pluginmetadatareader.h"
#include "pluginpersistentstate.h"
#include "pluginlifecyclesupervisor.h"
#include "plugincapabilityregistry.h"
#include <memory>
#include <functional>

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>

class IPluginWidget;
class QPluginLoader;
class PluginWidgetHost;

class PluginManager : public QObject
{
    Q_OBJECT

public:
    enum class PluginState
    {
        Discovered,
        Loaded,
        Initialized,
        Started,
        Stopped,
        Failed,
        Disabled
    };

    using PluginMetadata = ::PluginMetadata;

    struct PluginInfo
    {
        QString id;
        QString filePath;
        QString name;
        QString version;
        QString description;
        QString author;
        QStringList dependencies;
        QStringList capabilities;
        QStringList metadataWarnings;
        PluginNavigationPlacement navigationPlacement = PluginNavigationPlacement::Hidden;
        bool defaultEnabled = true;
        bool requiresSession = false;
        bool enabled = true;
        QString errorString;
        QDateTime discoveredAt;
        QDateTime loadedAt;
        QDateTime startedAt;
        PluginState state = PluginState::Discovered;
        quint64 activeGeneration = 0;
        QByteArray sourceDigest;
        bool transactionPending = false;
        PluginLifecycleState lifecycleState = PluginLifecycleState::Discovered;
        QString rollbackDiagnostic;
        QStringList providedCapabilities;
        QStringList resolvedCapabilities;
        QByteArray failedSourceDigest;
    };

    explicit PluginManager(QObject* parent = nullptr);
    ~PluginManager();

    void setCorePlugin(IBasePlugin* core);
    IBasePlugin* corePlugin() const;

    void setPluginDirectories(const QStringList& directories);
    QStringList pluginDirectories() const;
    void addPluginDirectory(const QString& directory);

    void setAutoLoadEnabled(bool enabled);
    bool isAutoLoadEnabled() const;
    void setHotReloadEnabled(bool enabled);
    bool isHotReloadEnabled() const;

    QStringList pluginFileNameFilters() const;
    QList<PluginInfo> loadedPlugins() const;
    QList<PluginInfo> knownPlugins() const;
    QStringList loadedPluginIds() const;
    QStringList disabledPluginIds() const;
    QString pluginIdForCapability(const QString& capability) const;
    // Borrowed GUI-thread object, valid only for the current started generation.
    QObject* pluginCapability(const QString& capability, const QString& versionRange) const;
    PluginInfo pluginInfo(const QString& pluginId) const;
    IPluginWidget* pluginWidget(const QString& pluginId) const;

    QList<PluginMetadata> discoverPlugins() const;
    PluginMetadata readPluginMetadata(const QString& filePath) const;

    // Startup only. May repeat the same step to repaint without processing input.
    // Progress is synchronous on the caller thread. (0, 0) means discovering,
    // then (1..total, total) follows loading order. A slow step can repeat.
    void autoLoad(const std::function<void(int, int)>& progress = {});
    bool loadPlugin(const QString& filePath, QString* errorString = nullptr);
    bool startPlugin(const QString& pluginId, QString* errorString = nullptr);
    bool stopPlugin(const QString& pluginId, QString* errorString = nullptr);
    bool unloadPlugin(const QString& pluginId, QString* errorString = nullptr, bool force = false);
    bool reloadPlugin(const QString& pluginId, QString* errorString = nullptr);
    bool requestReload(const QString& pluginId, QString* errorString = nullptr);
    void setWidgetHost(PluginWidgetHost* host);
    bool enablePlugin(const QString& pluginId, QString* errorString = nullptr);
    bool disablePlugin(const QString& pluginId, QString* errorString = nullptr);
    void unloadAll();

signals:
    // Null withdraws this provider before plugin code is stopped or unloaded.
    void activeToolProviderChanged(const QString& id, QObject* instance);
    void pluginDiagnosticsChanged(const QString& pluginId);
    void pluginDiscovered(const QString& pluginId);
    void pluginLoaded(const QString& pluginId);
    void pluginStarted(const QString& pluginId);
    void pluginAboutToStop(const QString& pluginId);
    void pluginStopped(const QString& pluginId);
    void pluginAboutToUnload(const QString& pluginId);
    void pluginUnloaded(const QString& pluginId);
    void pluginReloaded(const QString& pluginId);
    void reloadFinished(const QString& pluginId, bool success, const QString& diagnostic);
    void pluginDisabled(const QString& pluginId);
    void pluginEnabled(const QString& pluginId);
    void pluginStateChanged(const QString& pluginId, PluginManager::PluginState state);
    void pluginLoadFailed(const QString& filePath, const QString& errorString);

private slots:
    void onPluginFileChanged(const QString& path);
    void onPluginDirectoryChanged(const QString& path);

private:
    bool loadPluginImpl(const QString& path, QString* error, const std::function<void()>& checkpoint);
    struct PluginRecord
    {
        QString id;
        QString filePath;
        PluginLoadArtifact artifact;
        QString name;
        QString version;
        QString description;
        QString author;
        QStringList dependencies;
        QStringList capabilities;
        QStringList metadataWarnings;
        QList<PluginCapabilityRequirement> requirements;
        QList<PluginCapabilityProvision> provisions;
        PluginNavigationPlacement navigationPlacement = PluginNavigationPlacement::Hidden;
        bool defaultEnabled = true;
        bool requiresSession = false;
        QString errorString;
        QDateTime discoveredAt;
        QDateTime loadedAt;
        QDateTime startedAt;
        IBasePlugin* plugin = nullptr;
        QPluginLoader* loader = nullptr;
        QPointer<QObject> instance;
        bool cleaned = false;
        PluginState state = PluginState::Discovered;
    };

    struct ReloadTransaction
    {
        PluginRecord active;
        PluginRecord staged;
        quint64 id = 0;
        bool prepared = false;
        bool committed = false;
        PluginLifecycleState state = PluginLifecycleState::Started;
    };

    bool enqueueReload(const QString& pluginId, bool automatic, QString* errorString);
    QPluginLoader* createLoader(const QString& filePath);
    bool disposeGeneration(PluginRecord& record, QString* errorString);
    bool requirementsSatisfied(const PluginRecord& record, QString* errorString) const;
    void finishReload(const PluginLifecycleCompletion& completion);
    void shutdownTransactions();

    QString normalizePath(const QString& path) const;
    void refreshWatcher();
    bool dependenciesSatisfied(const QStringList& dependencies, QString* errorString = nullptr) const;
    bool hasLoadedDependents(const QString& pluginId, QStringList* dependents = nullptr) const;
    QStringList loadedDependentsRecursive(const QString& pluginId) const;
    void rememberFailure(const PluginMetadata& metadata, const QString& errorString);
    void setRecordState(const QString& pluginId, PluginState state);
    PluginInfo toPluginInfo(const PluginRecord& record) const;
    PluginRecord pluginRecord(const QString& pluginId) const;
    QList<PluginMetadata> sortedByDependencies(const QList<PluginMetadata>& plugins) const;
    bool isPluginEnabled(const QString& pluginId, bool defaultEnabled) const;
    void rememberDiscovered(const PluginMetadata& metadata);
    void saveActivationOverrides();

private:
    IBasePlugin* m_core;
    QStringList m_pluginDirectories;
    QHash<QString, PluginRecord> m_plugins;
    QHash<QString, QString> m_pathToId;
    QHash<QString, PluginRecord> m_knownRecords;
    QHash<QString, bool> m_activationOverrides;
    PluginLoadCache m_loadCache;
    PluginMetadataReader m_metadataReader;
    PluginPersistentState m_persistentState;
    PluginHotReloadWatcher* m_watcher;
    bool m_autoLoadEnabled;
    bool m_hotReloadEnabled;
    quint64 m_nextGeneration = 1;
    quint64 m_nextTransaction = 1;
    PluginLifecycleSupervisor* m_supervisor;
    QPointer<PluginWidgetHost> m_widgetHost;
    PluginCapabilityRegistry m_capabilityRegistry;
    QHash<QString, std::shared_ptr<ReloadTransaction>> m_transactions;
    QList<PluginRecord> m_retainedGenerations;
    QHash<QString, QByteArray> m_failedDigests;
    QHash<QString, QString> m_rollbackDiagnostics;
    QSet<QString> m_scheduledReloads;
};

#endif // PLUGINMANAGER_H
