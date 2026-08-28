#ifndef PLUGINHOTRELOADWATCHER_H
#define PLUGINHOTRELOADWATCHER_H

#include <QObject>
#include <QStringList>

class QFileSystemWatcher;

class PluginHotReloadWatcher : public QObject
{
    Q_OBJECT

public:
    explicit PluginHotReloadWatcher(QObject* parent = nullptr);

    void setHotReloadEnabled(bool enabled);
    bool isHotReloadEnabled() const;

    void setPluginDirectories(const QStringList& directories);
    QStringList pluginDirectories() const;

    void setLoadedPluginFiles(const QStringList& files);
    QStringList loadedPluginFiles() const;

    void setWatchedPaths(bool hotReloadEnabled,
                         const QStringList& pluginDirectories,
                         const QStringList& loadedPluginFiles);
    void refresh();

signals:
    void pluginFileChanged(const QString& path);
    void pluginDirectoryChanged(const QString& path);

private:
    static QStringList normalizedUniquePaths(const QStringList& paths);

private:
    QFileSystemWatcher* m_watcher;
    QStringList m_pluginDirectories;
    QStringList m_loadedPluginFiles;
    bool m_hotReloadEnabled;
};

#endif // PLUGINHOTRELOADWATCHER_H
