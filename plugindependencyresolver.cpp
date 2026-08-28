#include "plugindependencyresolver.h"

#include <functional>

QList<PluginManager::PluginMetadata> PluginDependencyResolver::sortForLoad(
    const QList<PluginManager::PluginMetadata>& plugins,
    const QSet<QString>& alreadyAvailable)
{
    QList<PluginManager::PluginMetadata> sorted;
    QHash<QString, PluginManager::PluginMetadata> remaining;
    QSet<QString> available = alreadyAvailable;

    for (const PluginManager::PluginMetadata& metadata : plugins)
    {
        if (metadata.valid)
        {
            remaining.insert(metadata.id, metadata);
        }
    }

    while (!remaining.isEmpty())
    {
        bool progressed = false;
        const QStringList ids = remaining.keys();
        for (const QString& id : ids)
        {
            const PluginManager::PluginMetadata metadata = remaining.value(id);
            bool satisfied = true;
            for (const QString& dependency : metadata.dependencies)
            {
                const QString dep = dependency.trimmed();
                if (dep.isEmpty())
                {
                    continue;
                }
                if (!available.contains(dep))
                {
                    satisfied = false;
                    break;
                }
            }
            if (!satisfied)
            {
                continue;
            }

            sorted.append(metadata);
            available.insert(id);
            remaining.remove(id);
            progressed = true;
        }

        if (!progressed)
        {
            const QStringList idsLeft = remaining.keys();
            for (const QString& id : idsLeft)
            {
                sorted.append(remaining.take(id));
            }
        }
    }

    return sorted;
}

bool PluginDependencyResolver::hasDependents(const QString& pluginId,
                                             const QHash<QString, QStringList>& dependenciesByPlugin,
                                             QStringList* dependents)
{
    bool found = false;
    for (auto it = dependenciesByPlugin.begin(); it != dependenciesByPlugin.end(); ++it)
    {
        if (it.value().contains(pluginId))
        {
            found = true;
            if (dependents)
            {
                dependents->append(it.key());
            }
        }
    }
    return found;
}

QStringList PluginDependencyResolver::dependentsRecursive(
    const QString& pluginId,
    const QHash<QString, QStringList>& dependenciesByPlugin)
{
    QStringList result;
    std::function<void(const QString&)> visit = [&](const QString& id) {
        for (auto it = dependenciesByPlugin.begin(); it != dependenciesByPlugin.end(); ++it)
        {
            if (!it.value().contains(id) || result.contains(it.key()))
            {
                continue;
            }
            visit(it.key());
            result.append(it.key());
        }
    };
    visit(pluginId);
    return result;
}
