#include "dependencygraphalgorithms.h"

#include <QQueue>

#include <algorithm>
#include <functional>

namespace
{
QStringList sortedNeighbors(const QString& pluginId,
                            const PluginDependencyGraph& graph,
                            const QSet<QString>& allowed)
{
    QStringList result;
    for (const QString& providerId : graph.value(pluginId))
    {
        if (allowed.contains(providerId))
        {
            result.append(providerId);
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

QStringList deterministicPath(const QString& source,
                              const QString& destination,
                              const QSet<QString>& component,
                              const PluginDependencyGraph& graph)
{
    if (source == destination)
    {
        return {source};
    }
    QQueue<QString> queue;
    QSet<QString> visited{source};
    QHash<QString, QString> parent;
    queue.enqueue(source);
    while (!queue.isEmpty())
    {
        const QString current = queue.dequeue();
        for (const QString& neighbor : sortedNeighbors(current, graph, component))
        {
            if (visited.contains(neighbor))
            {
                continue;
            }
            visited.insert(neighbor);
            parent.insert(neighbor, current);
            if (neighbor == destination)
            {
                QStringList reversed{destination};
                QString step = destination;
                while (step != source)
                {
                    step = parent.value(step);
                    reversed.append(step);
                }
                std::reverse(reversed.begin(), reversed.end());
                return reversed;
            }
            queue.enqueue(neighbor);
        }
    }
    return {};
}

QStringList completeClosedPath(const QStringList& component,
                               const PluginDependencyGraph& graph)
{
    if (component.size() == 1)
    {
        return {component.first(), component.first()};
    }
    const QSet<QString> members(component.cbegin(), component.cend());
    const QString start = component.first();
    QString current = start;
    QStringList result{start};
    QSet<QString> covered{start};
    while (covered.size() < members.size())
    {
        QString target;
        for (const QString& candidate : component)
        {
            if (!covered.contains(candidate))
            {
                target = candidate;
                break;
            }
        }
        const QStringList path = deterministicPath(current, target, members, graph);
        for (qsizetype index = 1; index < path.size(); ++index)
        {
            result.append(path.at(index));
            covered.insert(path.at(index));
        }
        current = target;
    }
    const QStringList closure = deterministicPath(current, start, members, graph);
    for (qsizetype index = 1; index < closure.size(); ++index)
    {
        result.append(closure.at(index));
    }
    return result;
}
}

QList<PluginCyclicComponent> DependencyGraphAlgorithms::cyclicComponents(
    const QStringList& pluginIds,
    const PluginDependencyGraph& graph)
{
    int nextIndex = 0;
    QHash<QString, int> indices;
    QHash<QString, int> lowLinks;
    QSet<QString> onStack;
    QStringList stack;
    QList<QStringList> components;
    const QSet<QString> allPlugins(pluginIds.cbegin(), pluginIds.cend());
    std::function<void(const QString&)> strongConnect = [&](const QString& pluginId) {
        indices.insert(pluginId, nextIndex);
        lowLinks.insert(pluginId, nextIndex++);
        stack.append(pluginId);
        onStack.insert(pluginId);
        for (const QString& providerId : sortedNeighbors(pluginId, graph, allPlugins))
        {
            if (!indices.contains(providerId))
            {
                strongConnect(providerId);
                lowLinks[pluginId] = qMin(lowLinks.value(pluginId),
                                          lowLinks.value(providerId));
            }
            else if (onStack.contains(providerId))
            {
                lowLinks[pluginId] = qMin(lowLinks.value(pluginId),
                                          indices.value(providerId));
            }
        }
        if (lowLinks.value(pluginId) != indices.value(pluginId))
        {
            return;
        }
        QStringList component;
        while (!stack.isEmpty())
        {
            const QString member = stack.takeLast();
            onStack.remove(member);
            component.append(member);
            if (member == pluginId)
            {
                break;
            }
        }
        std::sort(component.begin(), component.end());
        if (component.size() > 1
            || graph.value(component.first()).contains(component.first()))
        {
            components.append(component);
        }
    };
    for (const QString& pluginId : pluginIds)
    {
        if (!indices.contains(pluginId))
        {
            strongConnect(pluginId);
        }
    }
    std::sort(components.begin(), components.end(), [](const QStringList& left,
                                                        const QStringList& right) {
        return left.join(QLatin1Char('\x1f')) < right.join(QLatin1Char('\x1f'));
    });
    QList<PluginCyclicComponent> result;
    for (const QStringList& members : components)
    {
        result.append({members, completeClosedPath(members, graph)});
    }
    return result;
}

QStringList DependencyGraphAlgorithms::topologicalOrder(
    const QStringList& pluginIds,
    const PluginDependencyGraph& graph)
{
    const QSet<QString> allowed(pluginIds.cbegin(), pluginIds.cend());
    QHash<QString, int> dependencyCounts;
    PluginDependencyGraph consumersByProvider;
    for (const QString& pluginId : pluginIds)
    {
        const QStringList providers = sortedNeighbors(pluginId, graph, allowed);
        dependencyCounts.insert(pluginId, providers.size());
        for (const QString& providerId : providers)
        {
            consumersByProvider[providerId].insert(pluginId);
        }
    }
    QStringList ready;
    for (const QString& pluginId : pluginIds)
    {
        if (dependencyCounts.value(pluginId) == 0)
        {
            ready.append(pluginId);
        }
    }
    std::sort(ready.begin(), ready.end());
    QStringList result;
    while (!ready.isEmpty())
    {
        const QString providerId = ready.takeFirst();
        result.append(providerId);
        QStringList consumers = consumersByProvider.value(providerId).values();
        std::sort(consumers.begin(), consumers.end());
        for (const QString& consumerId : consumers)
        {
            const int remaining = dependencyCounts.value(consumerId) - 1;
            dependencyCounts.insert(consumerId, remaining);
            if (remaining == 0)
            {
                ready.append(consumerId);
                std::sort(ready.begin(), ready.end());
            }
        }
    }
    return result;
}
