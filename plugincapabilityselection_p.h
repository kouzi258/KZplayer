#pragma once

#include "plugincapabilityregistry.h"

// The planner builds a sorted index once per planning round. The runtime
// registry enumerates sorted providers. Both must bind using the same rules.
namespace CapabilitySelection
{
QString candidateKey(const PluginCapabilityProvider& provider);
bool providerLess(const PluginCapabilityProvider& left,
                  const PluginCapabilityProvider& right);
PluginCapabilityResolution resolveSorted(
    const PluginCapabilityRequirement& requirement,
    const QList<PluginCapabilityProvider>& candidates,
    bool hasKnownInactive);
}
