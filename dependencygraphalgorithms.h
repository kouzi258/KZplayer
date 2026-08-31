#ifndef DEPENDENCYGRAPHALGORITHMS_H
#define DEPENDENCYGRAPHALGORITHMS_H

#include <QHash>
#include <QList>
#include <QSet>
#include <QStringList>

using PluginDependencyGraph = QHash<QString, QSet<QString>>;

struct PluginCyclicComponent
{
    QStringList members;
    QStringList closedPath;
};

class DependencyGraphAlgorithms
{
public:
    static QList<PluginCyclicComponent> cyclicComponents(
        const QStringList& pluginIds,
        const PluginDependencyGraph& graph);
    static QStringList topologicalOrder(
        const QStringList& pluginIds,
        const PluginDependencyGraph& graph);
};

#endif // DEPENDENCYGRAPHALGORITHMS_H
