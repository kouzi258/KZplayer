#include "plugincapabilityregistry.h"
#include "plugincapabilityselection_p.h"

#include <QHash>
#include <QSet>

#include <algorithm>

namespace
{
bool provisionLess(const PluginCapabilityProvision& left,
                   const PluginCapabilityProvision& right)
{
    if (left.capabilityId != right.capabilityId)
    {
        return left.capabilityId < right.capabilityId;
    }
    return QVersionNumber::compare(left.version.normalized(),
                                   right.version.normalized()) < 0;
}

bool normalizeProvisions(const QList<PluginCapabilityProvision>& input,
                         QList<PluginCapabilityProvision>* output)
{
    if (!output || input.isEmpty())
    {
        return false;
    }
    QSet<QString> capabilityIds;
    QList<PluginCapabilityProvision> normalized;
    for (PluginCapabilityProvision provision : input)
    {
        provision.capabilityId = provision.capabilityId.trimmed();
        if (provision.capabilityId.isEmpty() || provision.version.isNull()
            || capabilityIds.contains(provision.capabilityId))
        {
            return false;
        }
        capabilityIds.insert(provision.capabilityId);
        normalized.append(provision);
    }
    std::sort(normalized.begin(), normalized.end(), provisionLess);
    *output = normalized;
    return true;
}

bool identicalProvisions(const QList<PluginCapabilityProvision>& left,
                         const QList<PluginCapabilityProvision>& right)
{
    if (left.size() != right.size())
    {
        return false;
    }
    for (qsizetype index = 0; index < left.size(); ++index)
    {
        if (left.at(index).capabilityId != right.at(index).capabilityId
            || left.at(index).version != right.at(index).version)
        {
            return false;
        }
    }
    return true;
}
}

namespace CapabilitySelection
{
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
    const int versionComparison = QVersionNumber::compare(left.version.normalized(),
                                                          right.version.normalized());
    if (versionComparison != 0)
    {
        return versionComparison > 0;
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

PluginCapabilityResolution resolveSorted(
    const PluginCapabilityRequirement& requirement,
    const QList<PluginCapabilityProvider>& candidates,
    bool hasKnownInactive)
{
    PluginCapabilityResolution result;
    if (requirement.capabilityId.trimmed().isEmpty())
    {
        result.failure = PluginCapabilityResolutionFailure::InvalidRequirement;
        result.diagnostic = QStringLiteral("Capability ID cannot be empty");
        return result;
    }
    PluginVersionRange range;
    QString error;
    if (!PluginVersionRange::parse(requirement.versionRange, &range, &error))
    {
        result.failure = PluginCapabilityResolutionFailure::InvalidRequirement;
        result.diagnostic = QStringLiteral("Invalid version range for capability '%1': %2")
                                .arg(requirement.capabilityId, error);
        return result;
    }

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
        else if (hasKnownInactive)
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
}

using CapabilitySelection::candidateKey;
using CapabilitySelection::providerLess;

bool PluginCapabilityRegistry::stageGeneration(
    const QString& providerId,
    quint64 generation,
    const QList<PluginCapabilityProvision>& provisions)
{
    const QString normalizedProviderId = providerId.trimmed();
    QList<PluginCapabilityProvision> normalizedProvisions;
    if (normalizedProviderId.isEmpty()
        || !normalizeProvisions(provisions, &normalizedProvisions))
    {
        return false;
    }

    for (const GenerationRecord& record : m_generations)
    {
        if (record.providerId == normalizedProviderId
            && record.generation == generation)
        {
            return identicalProvisions(record.provisions, normalizedProvisions);
        }
    }
    m_generations.append({normalizedProviderId,
                          generation,
                          normalizedProvisions,
                          PluginCapabilityAvailability::Staged,
                          false});
    return true;
}

bool PluginCapabilityRegistry::commitGeneration(const QString& providerId,
                                                quint64 generation)
{
    auto target = std::find_if(m_generations.begin(),
                               m_generations.end(),
                               [&](const GenerationRecord& record) {
        return record.providerId == providerId && record.generation == generation;
    });
    if (target == m_generations.end())
    {
        return false;
    }
    if (target->availability == PluginCapabilityAvailability::Started)
    {
        return true;
    }
    if (target->availability != PluginCapabilityAvailability::Staged)
    {
        return false;
    }
    for (GenerationRecord& record : m_generations)
    {
        if (record.providerId == providerId)
        {
            record.availability = record.generation == generation
                                      ? PluginCapabilityAvailability::Started
                                      : PluginCapabilityAvailability::Unavailable;
        }
    }
    target->committed = true;
    return true;
}

bool PluginCapabilityRegistry::restoreGeneration(const QString& providerId,
                                                 quint64 generation)
{
    auto target = std::find_if(m_generations.begin(),
                               m_generations.end(),
                               [&](const GenerationRecord& record) {
        return record.providerId == providerId && record.generation == generation;
    });
    if (target == m_generations.end() || !target->committed
        || target->availability != PluginCapabilityAvailability::Unavailable)
    {
        return false;
    }
    for (GenerationRecord& record : m_generations)
    {
        if (record.providerId == providerId)
        {
            record.availability = record.generation == generation
                                      ? PluginCapabilityAvailability::Started
                                      : PluginCapabilityAvailability::Unavailable;
        }
    }
    return true;
}

bool PluginCapabilityRegistry::deactivateGeneration(const QString& providerId,
                                                    quint64 generation)
{
    for (GenerationRecord& record : m_generations)
    {
        if (record.providerId == providerId && record.generation == generation)
        {
            record.availability = PluginCapabilityAvailability::Unavailable;
            return true;
        }
    }
    return false;
}

bool PluginCapabilityRegistry::removeGeneration(const QString& providerId,
                                                quint64 generation)
{
    const auto target = std::find_if(m_generations.cbegin(),
                                     m_generations.cend(),
                                     [&](const GenerationRecord& record) {
        return record.providerId == providerId && record.generation == generation;
    });
    if (target == m_generations.cend()
        || target->availability != PluginCapabilityAvailability::Unavailable)
    {
        return false;
    }
    const qsizetype before = m_generations.size();
    m_generations.removeIf([&](const GenerationRecord& record) {
        return record.providerId == providerId && record.generation == generation;
    });
    return m_generations.size() != before;
}

QList<PluginCapabilityProvider> PluginCapabilityRegistry::providers(
    const QString& capabilityId) const
{
    QList<PluginCapabilityProvider> result;
    for (const GenerationRecord& record : m_generations)
    {
        for (const PluginCapabilityProvision& provision : record.provisions)
        {
            if (!capabilityId.isEmpty() && provision.capabilityId != capabilityId)
            {
                continue;
            }
            result.append({provision.capabilityId,
                           provision.version,
                           record.providerId,
                           record.generation,
                           record.availability,
                           PluginCapabilityProviderOrigin::Registry});
        }
    }
    std::sort(result.begin(), result.end(), providerLess);
    return result;
}

QList<PluginCapabilityProvider> PluginCapabilityRegistry::startedProviders() const
{
    QList<PluginCapabilityProvider> result;
    for (const PluginCapabilityProvider& provider : providers())
    {
        if (provider.availability == PluginCapabilityAvailability::Started)
        {
            result.append(provider);
        }
    }
    return result;
}

PluginCapabilityResolution PluginCapabilityRegistry::resolve(
    const PluginCapabilityRequirement& requirement) const
{
    QList<PluginCapabilityProvider> candidates;
    bool hasInactive = false;
    for (const PluginCapabilityProvider& provider : providers(requirement.capabilityId))
    {
        if (provider.availability == PluginCapabilityAvailability::Started)
        {
            candidates.append(provider);
        }
        else
        {
            hasInactive = true;
        }
    }
    return CapabilitySelection::resolveSorted(requirement, candidates, hasInactive);
}

PluginCapabilityResolution PluginCapabilityRegistry::resolveForPlanning(
    const PluginCapabilityRequirement& requirement,
    const QList<PluginCapabilityProvider>& prospectiveProviders) const
{
    QHash<QString, PluginCapabilityProvider> deduplicated;
    bool hasInactive = false;
    for (const PluginCapabilityProvider& provider : providers(requirement.capabilityId))
    {
        if (provider.availability == PluginCapabilityAvailability::Started)
        {
            deduplicated.insert(candidateKey(provider), provider);
        }
        else
        {
            hasInactive = true;
        }
    }
    for (const PluginCapabilityProvider& provider : prospectiveProviders)
    {
        if (provider.capabilityId != requirement.capabilityId
            || provider.origin != PluginCapabilityProviderOrigin::Prospective
            || provider.availability != PluginCapabilityAvailability::Staged)
        {
            continue;
        }
        const QString key = candidateKey(provider);
        if (!deduplicated.contains(key))
        {
            deduplicated.insert(key, provider);
        }
    }
    auto candidates = deduplicated.values();
    std::sort(candidates.begin(), candidates.end(), providerLess);
    return CapabilitySelection::resolveSorted(requirement, candidates, hasInactive);
}
