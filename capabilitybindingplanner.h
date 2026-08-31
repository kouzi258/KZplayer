#ifndef CAPABILITYBINDINGPLANNER_H
#define CAPABILITYBINDINGPLANNER_H

#include "dependencygraphalgorithms.h"
#include "plugincapabilityregistry.h"

#include <QMap>

struct CapabilityBindingPlugin
{
    QString pluginId;
    QList<PluginCapabilityRequirement> requirements;
};

struct CapabilityBindingMessage
{
    QString pluginId;
    QString capabilityId;
    QString message;
};

struct CapabilityBindingRejection
{
    QString capabilityId;
    QString message;
};

struct CapabilityBindingPlannerResult
{
    PluginDependencyGraph dependencies;
    QMap<QString, QList<CapabilityBindingRejection>> rejections;
    QList<CapabilityBindingMessage> diagnostics;
    QList<CapabilityBindingMessage> history;
    QList<QStringList> cycles;
    QStringList startOrder;
    QStringList stopOrder;
    bool converged = false;
};

class CapabilityBindingPlanner
{
public:
    static CapabilityBindingPlannerResult build(
        const QList<CapabilityBindingPlugin>& plugins,
        const PluginCapabilityRegistry& registry,
        const QList<PluginCapabilityProvider>& prospectiveProviders,
        const QMap<QString, QList<CapabilityBindingRejection>>& initialRejections = {});
};

#endif // CAPABILITYBINDINGPLANNER_H
