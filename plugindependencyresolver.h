#ifndef PLUGINDEPENDENCYRESOLVER_H
#define PLUGINDEPENDENCYRESOLVER_H

#include "pluginmanager.h"

#include <QHash>
#include <QSet>
#include <QStringList>

class PluginDependencyResolver
{
public:
    static QList<PluginManager::PluginMetadata> sortForLoad(const QList<PluginManager::PluginMetadata>& plugins,
                                                            const QSet<QString>& alreadyAvailable);
    static bool hasDependents(const QString& pluginId,
                              const QHash<QString, QStringList>& dependenciesByPlugin,
                              QStringList* dependents = nullptr);
    static QStringList dependentsRecursive(const QString& pluginId,
                                           const QHash<QString, QStringList>& dependenciesByPlugin);
};

#endif // PLUGINDEPENDENCYRESOLVER_H
