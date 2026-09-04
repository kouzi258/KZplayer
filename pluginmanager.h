#ifndef PLUGINMANAGER_H
#define PLUGINMANAGER_H

#include "interface/IBasePlugin.h"
#include "pluginhotreloadwatcher.h"
#include "pluginloadcache.h"
#include "pluginmetadatareader.h"
#include "pluginpersistentstate.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>

class IPluginWidget;
class QPluginLoader;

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
    PluginInfo pluginInfo(const QString& pluginId) const;
    IPluginWidget* pluginWidget(const QString& pluginId) const;

    QList<PluginMetadata> discoverPlugins() const;
    PluginMetadata readPluginMetadata(const QString& filePath) const;

    void autoLoad();
    bool loadPlugin(const QString& filePath, QString* errorString = nullptr);
    bool startPlugin(const QString& pluginId, QString* errorString = nullptr);
    bool stopPlugin(const QString& pluginId, QString* errorString = nullptr);
    bool unloadPlugin(const QString& pluginId, QString* errorString = nullptr, bool force = false);
    bool reloadPlugin(const QString& pluginId, QString* errorString = nullptr);
    bool enablePlugin(const QString& pluginId, QString* errorString = nullptr);
    bool disablePlugin(const QString& pluginId, QString* errorString = nullptr);
    void unloadAll();

signals:
    void pluginDiscovered(const QString& pluginId);
    void pluginLoaded(const QString& pluginId);
    void pluginStarted(const QString& pluginId);
    void pluginAboutToStop(const QString& pluginId);
    void pluginStopped(const QString& pluginId);
    void pluginAboutToUnload(const QString& pluginId);
    void pluginUnloaded(const QString& pluginId);
    void pluginReloaded(const QString& pluginId);
    void pluginDisabled(const QString& pluginId);
    void pluginEnabled(const QString& pluginId);
    void pluginStateChanged(const QString& pluginId, PluginManager::PluginState state);
    void pluginLoadFailed(const QString& filePath, const QString& errorString);

private slots:
    void onPluginFileChanged(const QString& path);
    void onPluginDirectoryChanged(const QString& path);

private:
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
        PluginNavigationPlacement navigationPlacement = PluginNavigationPlacement::Hidden;
        bool defaultEnabled = true;
        bool requiresSession = false;
        QString errorString;
        QDateTime discoveredAt;
        QDateTime loadedAt;
        QDateTime startedAt;
        IBasePlugin* plugin = nullptr;
        QPluginLoader* loader = nullptr;
        PluginState state = PluginState::Discovered;
    };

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
};

#endif // PLUGINMANAGER_H
