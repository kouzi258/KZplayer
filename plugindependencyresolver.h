#ifndef PLUGINDEPENDENCYRESOLVER_H
#define PLUGINDEPENDENCYRESOLVER_H

#include "plugincapabilityregistry.h"
#include "pluginmetadata.h"

#include <QHash>
#include <QSet>
#include <QStringList>

struct PluginDependencyDiagnostic
{
    QString pluginId;
    QString capabilityId;
    QString message;
};

struct PluginDependencyRejectionReason
{
    QString capabilityId;
    QString message;
};

struct PluginDependencyRejection
{
    QString pluginId;
    QList<PluginDependencyRejectionReason> reasons;
};

struct PluginBindingHistoryEntry
{
    QString pluginId;
    QString capabilityId;
    QString message;
};

struct PluginDependencyPlan
{
    QStringList startOrder;
    QStringList stopOrder;
    QList<PluginDependencyDiagnostic> diagnostics;
    QList<PluginDependencyRejection> rejections;
    QList<PluginBindingHistoryEntry> bindingHistory;
    QList<QStringList> cycles;
    QStringList cycle;
    bool valid = false;
};

class PluginDependencyResolver
{
public:
    static PluginDependencyPlan buildPlan(
        const QList<PluginMetadata>& plugins,
        const PluginCapabilityRegistry& registry);

    // Compatibility adapter for PluginManager until generation integration lands.
    static QList<PluginMetadata> sortForLoad(const QList<PluginMetadata>& plugins,
                                             const QSet<QString>& alreadyAvailable);
    static bool hasDependents(const QString& pluginId,
                              const QHash<QString, QStringList>& dependenciesByPlugin,
                              QStringList* dependents = nullptr);
    static QStringList dependentsRecursive(
        const QString& pluginId,
        const QHash<QString, QStringList>& dependenciesByPlugin);
};

#endif // PLUGINDEPENDENCYRESOLVER_H
