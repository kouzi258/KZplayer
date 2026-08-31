#include "plugindependencyresolver.h"

#include "capabilitybindingplanner.h"

#include <QMap>

#include <algorithm>
#include <functional>

namespace
{
QString pluginIdentityCapability(const QString& pluginId)
{
    return QStringLiteral("plugin.identity/%1").arg(pluginId);
}

void appendDiagnostic(QList<PluginDependencyDiagnostic>* diagnostics,
                      const PluginDependencyDiagnostic& diagnostic)
{
    for (const PluginDependencyDiagnostic& existing : *diagnostics)
    {
        if (existing.pluginId == diagnostic.pluginId
            && existing.capabilityId == diagnostic.capabilityId
            && existing.message == diagnostic.message)
        {
            return;
        }
    }
    diagnostics->append(diagnostic);
}

QList<PluginCapabilityRequirement> adaptedRequirements(
    const PluginMetadata& metadata,
    QList<PluginDependencyDiagnostic>* diagnostics)
{
    QList<PluginCapabilityRequirement> requirements = metadata.requirements;
    QStringList dependencies;
    for (const QString& dependency : metadata.dependencies)
    {
        const QString trimmed = dependency.trimmed();
        if (!trimmed.isEmpty() && !dependencies.contains(trimmed))
        {
            dependencies.append(trimmed);
        }
    }
    std::sort(dependencies.begin(), dependencies.end());
    for (const QString& dependency : dependencies)
    {
        const QString capabilityId = pluginIdentityCapability(dependency);
        requirements.append({capabilityId, QStringLiteral("*"), true});
        appendDiagnostic(
            diagnostics,
            {metadata.id,
             capabilityId,
             QStringLiteral(
                 "Legacy plugin-ID dependency '%1' is deprecated; declare a versioned capability requirement")
                 .arg(dependency)});
    }
    std::sort(requirements.begin(), requirements.end(),
              [](const PluginCapabilityRequirement& left,
                 const PluginCapabilityRequirement& right) {
        if (left.capabilityId != right.capabilityId)
        {
            return left.capabilityId < right.capabilityId;
        }
        if (left.versionRange != right.versionRange)
        {
            return left.versionRange < right.versionRange;
        }
        return left.required && !right.required;
    });
    return requirements;
}
}

PluginDependencyPlan PluginDependencyResolver::buildPlan(
    const QList<PluginMetadata>& plugins,
    const PluginCapabilityRegistry& registry)
{
    PluginDependencyPlan plan;
    QList<PluginMetadata> ordered = plugins;
    std::sort(ordered.begin(), ordered.end(), [](const PluginMetadata& left,
                                                  const PluginMetadata& right) {
        if (left.id != right.id)
        {
            return left.id < right.id;
        }
        return left.filePath < right.filePath;
    });

    QHash<QString, int> idCounts;
    for (const PluginMetadata& metadata : ordered)
    {
        if (!metadata.id.trimmed().isEmpty())
        {
            idCounts[metadata.id] += 1;
        }
    }

    QList<CapabilityBindingPlugin> bindingPlugins;
    QList<PluginCapabilityProvider> prospectiveProviders;
    QMap<QString, QList<CapabilityBindingRejection>> initialRejections;
    for (const PluginMetadata& metadata : ordered)
    {
        const QString rejectionId = metadata.id.trimmed().isEmpty()
                                        ? QStringLiteral("<invalid-plugin>")
                                        : metadata.id;
        if (!metadata.valid || metadata.id.trimmed().isEmpty())
        {
            initialRejections[rejectionId].append(
                {{}, QStringLiteral("Plugin metadata is invalid")});
            continue;
        }
        if (idCounts.value(metadata.id) > 1)
        {
            if (!initialRejections.contains(metadata.id))
            {
                initialRejections[metadata.id].append(
                    {{}, QStringLiteral("Duplicate plugin ID in dependency plan")});
            }
            continue;
        }

        bindingPlugins.append({metadata.id,
                               adaptedRequirements(metadata,
                                                   &plan.diagnostics)});
        prospectiveProviders.append({pluginIdentityCapability(metadata.id),
                                     QVersionNumber(0, 0, 0),
                                     metadata.id,
                                     0,
                                     PluginCapabilityAvailability::Staged,
                                     PluginCapabilityProviderOrigin::Prospective});
        for (const PluginCapabilityProvision& provision : metadata.providedCapabilities)
        {
            prospectiveProviders.append({provision.capabilityId,
                                         provision.version,
                                         metadata.id,
                                         0,
                                         PluginCapabilityAvailability::Staged,
                                         PluginCapabilityProviderOrigin::Prospective});
        }
    }

    const CapabilityBindingPlannerResult binding = CapabilityBindingPlanner::build(
        bindingPlugins,
        registry,
        prospectiveProviders,
        initialRejections);
    plan.startOrder = binding.startOrder;
    plan.stopOrder = binding.stopOrder;
    plan.cycles = binding.cycles;
    if (!plan.cycles.isEmpty())
    {
        plan.cycle = plan.cycles.first();
    }
    for (auto it = binding.rejections.cbegin(); it != binding.rejections.cend(); ++it)
    {
        PluginDependencyRejection rejection;
        rejection.pluginId = it.key();
        for (const CapabilityBindingRejection& reason : it.value())
        {
            rejection.reasons.append({reason.capabilityId, reason.message});
        }
        plan.rejections.append(rejection);
    }
    for (const CapabilityBindingMessage& diagnostic : binding.diagnostics)
    {
        appendDiagnostic(&plan.diagnostics,
                         {diagnostic.pluginId,
                          diagnostic.capabilityId,
                          diagnostic.message});
    }
    for (const CapabilityBindingMessage& event : binding.history)
    {
        plan.bindingHistory.append({event.pluginId,
                                    event.capabilityId,
                                    event.message});
    }
    plan.valid = plan.rejections.isEmpty();
    return plan;
}

QList<PluginMetadata> PluginDependencyResolver::sortForLoad(
    const QList<PluginMetadata>& plugins,
    const QSet<QString>& alreadyAvailable)
{
    QList<PluginMetadata> validMetadata;
    for (const PluginMetadata& metadata : plugins)
    {
        if (metadata.valid)
        {
            validMetadata.append(metadata);
        }
    }
    PluginCapabilityRegistry registry;
    QStringList availableIds = alreadyAvailable.values();
    std::sort(availableIds.begin(), availableIds.end());
    for (const QString& pluginId : availableIds)
    {
        registry.stageGeneration(pluginId,
                                 0,
                                 {{pluginIdentityCapability(pluginId),
                                   QVersionNumber(0, 0, 0)}});
        registry.commitGeneration(pluginId, 0);
    }
    const PluginDependencyPlan plan = buildPlan(validMetadata, registry);
    QHash<QString, PluginMetadata> byId;
    for (const PluginMetadata& metadata : validMetadata)
    {
        byId.insert(metadata.id, metadata);
    }
    QList<PluginMetadata> result;
    for (const QString& pluginId : plan.startOrder)
    {
        result.append(byId.value(pluginId));
    }
    return result;
}

bool PluginDependencyResolver::hasDependents(
    const QString& pluginId,
    const QHash<QString, QStringList>& dependenciesByPlugin,
    QStringList* dependents)
{
    QStringList found;
    for (auto it = dependenciesByPlugin.cbegin();
         it != dependenciesByPlugin.cend();
         ++it)
    {
        if (it.value().contains(pluginId))
        {
            found.append(it.key());
        }
    }
    std::sort(found.begin(), found.end());
    if (dependents)
    {
        dependents->append(found);
    }
    return !found.isEmpty();
}

QStringList PluginDependencyResolver::dependentsRecursive(
    const QString& pluginId,
    const QHash<QString, QStringList>& dependenciesByPlugin)
{
    QStringList result;
    QSet<QString> visited{pluginId};
    std::function<void(const QString&)> visit = [&](const QString& id) {
        QStringList pluginIds = dependenciesByPlugin.keys();
        std::sort(pluginIds.begin(), pluginIds.end());
        for (const QString& candidateId : pluginIds)
        {
            if (!dependenciesByPlugin.value(candidateId).contains(id)
                || visited.contains(candidateId))
            {
                continue;
            }
            visited.insert(candidateId);
            visit(candidateId);
            result.append(candidateId);
        }
    };
    visit(pluginId);
    return result;
}
