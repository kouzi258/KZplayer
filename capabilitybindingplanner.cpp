#include "capabilitybindingplanner.h"

#include <algorithm>

namespace
{
using CandidateIndex = QHash<QString, QList<PluginCapabilityProvider>>;

struct SelectedBinding
{
    PluginCapabilityProvider provider;
};

QString candidateKey(const PluginCapabilityProvider& provider)
{
    return provider.capabilityId + QLatin1Char('\x1f')
           + provider.version.normalized().toString() + QLatin1Char('\x1f')
           + provider.providerId + QLatin1Char('\x1f')
           + QString::number(provider.generation);
}

bool providerLess(const PluginCapabilityProvider& left,
                  const PluginCapabilityProvider& right)
{
    const int version = QVersionNumber::compare(left.version.normalized(),
                                                right.version.normalized());
    if (version != 0)
    {
        return version > 0;
    }
    if (left.providerId != right.providerId)
    {
        return left.providerId < right.providerId;
    }
    if (left.generation != right.generation)
    {
        return left.generation > right.generation;
    }
    return left.origin == PluginCapabilityProviderOrigin::Registry
           && right.origin == PluginCapabilityProviderOrigin::Prospective;
}

CandidateIndex buildIndex(
    const QList<PluginCapabilityProvider>& startedProviders,
    const QList<PluginCapabilityProvider>& prospectiveProviders,
    const QMap<QString, QList<CapabilityBindingRejection>>& rejected,
    const QSet<QString>& plannedProviderIds)
{
    QHash<QString, PluginCapabilityProvider> deduplicated;
    for (const PluginCapabilityProvider& provider : startedProviders)
    {
        if (provider.availability == PluginCapabilityAvailability::Started
            && provider.origin == PluginCapabilityProviderOrigin::Registry)
        {
            deduplicated.insert(candidateKey(provider), provider);
        }
    }
    for (const PluginCapabilityProvider& provider : prospectiveProviders)
    {
        if (provider.availability != PluginCapabilityAvailability::Staged
            || provider.origin != PluginCapabilityProviderOrigin::Prospective
            || !plannedProviderIds.contains(provider.providerId)
            || rejected.contains(provider.providerId))
        {
            continue;
        }
        const QString key = candidateKey(provider);
        if (!deduplicated.contains(key))
        {
            deduplicated.insert(key, provider);
        }
    }
    CandidateIndex index;
    for (const PluginCapabilityProvider& provider : deduplicated)
    {
        index[provider.capabilityId].append(provider);
    }
    for (auto it = index.begin(); it != index.end(); ++it)
    {
        std::sort(it.value().begin(), it.value().end(), providerLess);
    }
    return index;
}

PluginCapabilityResolution resolveIndexed(
    const PluginCapabilityRequirement& requirement,
    const CandidateIndex& index,
    const QSet<QString>& knownInactiveCapabilities)
{
    PluginCapabilityResolution result;
    PluginVersionRange range;
    QString error;
    if (!PluginVersionRange::parse(requirement.versionRange, &range, &error))
    {
        result.failure = PluginCapabilityResolutionFailure::InvalidRequirement;
        result.diagnostic = QStringLiteral("Invalid version range for capability '%1': %2")
                                .arg(requirement.capabilityId, error);
        return result;
    }
    const QList<PluginCapabilityProvider> candidates = index.value(
        requirement.capabilityId);
    for (const PluginCapabilityProvider& provider : candidates)
    {
        if (range.contains(provider.version))
        {
            result.compatibleProviders.append(provider);
        }
    }
    if (result.compatibleProviders.isEmpty())
    {
        if (!candidates.isEmpty())
        {
            result.failure = PluginCapabilityResolutionFailure::Incompatible;
            result.diagnostic = QStringLiteral(
                "Available providers for capability '%1' are incompatible with version range '%2'")
                                    .arg(requirement.capabilityId,
                                         requirement.versionRange);
        }
        else if (knownInactiveCapabilities.contains(requirement.capabilityId))
        {
            result.failure = PluginCapabilityResolutionFailure::NotStarted;
            result.diagnostic = QStringLiteral(
                "Capability '%1' is declared, but no provider is Started or included in this load plan")
                                    .arg(requirement.capabilityId);
        }
        else
        {
            result.failure = PluginCapabilityResolutionFailure::Missing;
            result.diagnostic = QStringLiteral("No provider declares capability '%1'")
                                    .arg(requirement.capabilityId);
        }
        return result;
    }
    result.resolved = true;
    result.provider = result.compatibleProviders.first();
    if (result.compatibleProviders.size() > 1)
    {
        result.diagnostic = QStringLiteral(
            "Capability '%1' has %2 compatible providers; selected '%3' version %4")
                                .arg(requirement.capabilityId)
                                .arg(result.compatibleProviders.size())
                                .arg(result.provider.providerId,
                                     result.provider.version.toString());
    }
    return result;
}

QString bindingKey(const QString& pluginId,
                   const PluginCapabilityRequirement& requirement)
{
    return pluginId + QLatin1Char('\x1f') + requirement.capabilityId
           + QLatin1Char('\x1f') + requirement.versionRange
           + QLatin1Char('\x1f') + (requirement.required ? QLatin1String("R")
                                                          : QLatin1String("O"));
}

void appendUnique(QList<CapabilityBindingMessage>* messages,
                  const CapabilityBindingMessage& message)
{
    for (const CapabilityBindingMessage& existing : *messages)
    {
        if (existing.pluginId == message.pluginId
            && existing.capabilityId == message.capabilityId
            && existing.message == message.message)
        {
            return;
        }
    }
    messages->append(message);
}

void reject(QMap<QString, QList<CapabilityBindingRejection>>* rejected,
            const QString& pluginId,
            const QString& capabilityId,
            const QString& reason)
{
    QList<CapabilityBindingRejection>& reasons = (*rejected)[pluginId];
    const auto duplicate = std::find_if(reasons.cbegin(),
                                        reasons.cend(),
                                        [&](const CapabilityBindingRejection& existing) {
        return existing.capabilityId == capabilityId
               && existing.message == reason;
    });
    if (duplicate == reasons.cend())
    {
        reasons.append({capabilityId, reason});
    }
}

QString failureMessage(const PluginCapabilityRequirement& requirement,
                       const PluginCapabilityResolution& resolution)
{
    switch (resolution.failure)
    {
    case PluginCapabilityResolutionFailure::Missing:
        return QStringLiteral("Missing required capability '%1' for version range '%2'")
            .arg(requirement.capabilityId, requirement.versionRange);
    case PluginCapabilityResolutionFailure::Incompatible:
        return QStringLiteral("Incompatible required capability '%1' for version range '%2': %3")
            .arg(requirement.capabilityId,
                 requirement.versionRange,
                 resolution.diagnostic);
    case PluginCapabilityResolutionFailure::NotStarted:
        return QStringLiteral("Required capability '%1' has no Started or discovered provider: %2")
            .arg(requirement.capabilityId, resolution.diagnostic);
    case PluginCapabilityResolutionFailure::InvalidRequirement:
        return QStringLiteral("Invalid required capability '%1': %2")
            .arg(requirement.capabilityId, resolution.diagnostic);
    case PluginCapabilityResolutionFailure::None:
        break;
    }
    return resolution.diagnostic;
}
}

CapabilityBindingPlannerResult CapabilityBindingPlanner::build(
    const QList<CapabilityBindingPlugin>& plugins,
    const PluginCapabilityRegistry& registry,
    const QList<PluginCapabilityProvider>& prospectiveProviders,
    const QMap<QString, QList<CapabilityBindingRejection>>& initialRejections)
{
    CapabilityBindingPlannerResult result;
    result.rejections = initialRejections;
    QHash<QString, int> descriptorCounts;
    for (const CapabilityBindingPlugin& plugin : plugins)
    {
        const QString pluginId = plugin.pluginId.trimmed();
        if (!pluginId.isEmpty())
        {
            ++descriptorCounts[pluginId];
        }
    }

    QList<CapabilityBindingPlugin> validPlugins;
    QSet<QString> plannedProviderIds;
    for (const CapabilityBindingPlugin& plugin : plugins)
    {
        const QString pluginId = plugin.pluginId.trimmed();
        if (pluginId.isEmpty())
        {
            reject(&result.rejections,
                   QStringLiteral("<invalid-plugin>"),
                   {},
                   QStringLiteral("Plugin descriptor ID is empty"));
            continue;
        }
        if (descriptorCounts.value(pluginId) > 1)
        {
            reject(&result.rejections,
                   pluginId,
                   {},
                   QStringLiteral("Duplicate plugin descriptor ID in dependency plan"));
            continue;
        }
        CapabilityBindingPlugin normalized = plugin;
        normalized.pluginId = pluginId;
        validPlugins.append(normalized);
        plannedProviderIds.insert(pluginId);
    }
    std::sort(validPlugins.begin(),
              validPlugins.end(),
              [](const CapabilityBindingPlugin& left,
                 const CapabilityBindingPlugin& right) {
        return left.pluginId < right.pluginId;
    });
    QStringList pluginIds;
    pluginIds.reserve(validPlugins.size());
    for (const CapabilityBindingPlugin& plugin : validPlugins)
    {
        pluginIds.append(plugin.pluginId);
    }
    const QList<PluginCapabilityProvider> started = registry.startedProviders();
    QSet<QString> knownInactiveCapabilities;
    for (const PluginCapabilityProvider& provider : registry.providers())
    {
        if (provider.availability != PluginCapabilityAvailability::Started)
        {
            knownInactiveCapabilities.insert(provider.capabilityId);
        }
    }
    const CandidateIndex allCandidates = buildIndex(started,
                                                     prospectiveProviders,
                                                     {},
                                                     plannedProviderIds);
    QHash<QString, SelectedBinding> previousBindings;
    const int maximumRounds = pluginIds.size() + 2;
    for (int round = 0; round < maximumRounds; ++round)
    {
        const QMap<QString, QList<CapabilityBindingRejection>> rejectedAtStart =
            result.rejections;
        const CandidateIndex candidates = buildIndex(started,
                                                      prospectiveProviders,
                                                      rejectedAtStart,
                                                      plannedProviderIds);
        PluginDependencyGraph currentDependencies;
        QHash<QString, SelectedBinding> currentBindings;
        QList<CapabilityBindingMessage> finalBindingDiagnostics;
        const int rejectedCount = result.rejections.size();
        for (const CapabilityBindingPlugin& plugin : validPlugins)
        {
            if (rejectedAtStart.contains(plugin.pluginId))
            {
                continue;
            }
            for (const PluginCapabilityRequirement& requirement : plugin.requirements)
            {
                const QString key = bindingKey(plugin.pluginId, requirement);
                const PluginCapabilityResolution resolution = resolveIndexed(
                    requirement, candidates, knownInactiveCapabilities);
                QString rejectedPreferred;
                const auto previous = previousBindings.constFind(key);
                if (previous != previousBindings.cend()
                    && rejectedAtStart.contains(previous->provider.providerId))
                {
                    rejectedPreferred = previous->provider.providerId;
                }
                else
                {
                    const PluginCapabilityResolution unfiltered = resolveIndexed(
                        requirement, allCandidates, knownInactiveCapabilities);
                    if (unfiltered.resolved
                        && rejectedAtStart.contains(unfiltered.provider.providerId))
                    {
                        rejectedPreferred = unfiltered.provider.providerId;
                    }
                }

                if (!resolution.resolved)
                {
                    if (!requirement.required)
                    {
                        if (!rejectedPreferred.isEmpty())
                        {
                            appendUnique(&result.history,
                                         {plugin.pluginId,
                                          requirement.capabilityId,
                                          QStringLiteral(
                                              "Optional capability '%1' was unbound because provider '%2' was rejected")
                                              .arg(requirement.capabilityId,
                                                   rejectedPreferred)});
                        }
                        continue;
                    }
                    const QString reason = rejectedPreferred.isEmpty()
                                               ? failureMessage(requirement, resolution)
                                               : QStringLiteral(
                                                     "All compatible providers for required capability '%1' were rejected after provider '%2' was rejected")
                                                     .arg(requirement.capabilityId,
                                                          rejectedPreferred);
                    reject(&result.rejections,
                           plugin.pluginId,
                           requirement.capabilityId,
                           reason);
                    continue;
                }

                if (!rejectedPreferred.isEmpty()
                    && rejectedPreferred != resolution.provider.providerId)
                {
                    appendUnique(&result.history,
                                 {plugin.pluginId,
                                  requirement.capabilityId,
                                  QStringLiteral(
                                      "Provider '%1' was rejected; fell back to '%2' version %3 for capability '%4'")
                                      .arg(rejectedPreferred,
                                           resolution.provider.providerId,
                                           resolution.provider.version.toString(),
                                           requirement.capabilityId)});
                }
                if (!resolution.diagnostic.isEmpty())
                {
                    appendUnique(&finalBindingDiagnostics,
                                 {plugin.pluginId,
                                  requirement.capabilityId,
                                  resolution.diagnostic});
                }
                currentBindings.insert(key, {resolution.provider});
                if (resolution.provider.origin
                        == PluginCapabilityProviderOrigin::Prospective
                    && resolution.provider.availability
                           == PluginCapabilityAvailability::Staged)
                {
                    currentDependencies[plugin.pluginId].insert(
                        resolution.provider.providerId);
                }
            }
        }
        previousBindings = currentBindings;
        result.dependencies = currentDependencies;
        if (result.rejections.size() != rejectedCount)
        {
            continue;
        }

        QStringList surviving;
        for (const QString& pluginId : pluginIds)
        {
            if (!result.rejections.contains(pluginId))
            {
                surviving.append(pluginId);
            }
        }
        const QList<PluginCyclicComponent> components =
            DependencyGraphAlgorithms::cyclicComponents(surviving,
                                                        currentDependencies);
        if (!components.isEmpty())
        {
            for (const PluginCyclicComponent& component : components)
            {
                if (!result.cycles.contains(component.closedPath))
                {
                    result.cycles.append(component.closedPath);
                }
                const QString reason = QStringLiteral("Dependency cycle detected: %1")
                                           .arg(component.closedPath.join(
                                               QStringLiteral(" -> ")));
                for (const QString& pluginId : component.members)
                {
                    reject(&result.rejections, pluginId, {}, reason);
                }
            }
            continue;
        }

        result.diagnostics = finalBindingDiagnostics;
        result.converged = true;
        break;
    }

    if (!result.converged)
    {
        for (const QString& pluginId : pluginIds)
        {
            if (!result.rejections.contains(pluginId))
            {
                reject(&result.rejections,
                       pluginId,
                       {},
                       QStringLiteral(
                           "Dependency resolution did not converge within its deterministic iteration bound"));
            }
        }
        result.dependencies.clear();
    }
    for (auto it = result.rejections.cbegin(); it != result.rejections.cend(); ++it)
    {
        for (const CapabilityBindingRejection& reason : it.value())
        {
            appendUnique(&result.diagnostics,
                         {it.key(), reason.capabilityId, reason.message});
        }
    }
    std::sort(result.cycles.begin(), result.cycles.end(), [](const QStringList& left,
                                                             const QStringList& right) {
        return left.join(QLatin1Char('\x1f')) < right.join(QLatin1Char('\x1f'));
    });
    QStringList valid;
    for (const QString& pluginId : pluginIds)
    {
        if (!result.rejections.contains(pluginId))
        {
            valid.append(pluginId);
        }
    }
    result.startOrder = DependencyGraphAlgorithms::topologicalOrder(valid,
                                                                    result.dependencies);
    result.stopOrder = result.startOrder;
    std::reverse(result.stopOrder.begin(), result.stopOrder.end());
    return result;
}
