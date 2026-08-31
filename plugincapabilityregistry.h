#ifndef PLUGINCAPABILITYREGISTRY_H
#define PLUGINCAPABILITYREGISTRY_H

#include "plugincapability.h"

#include <QList>
#include <QString>

enum class PluginCapabilityAvailability
{
    Staged,
    Started,
    Unavailable
};

enum class PluginCapabilityProviderOrigin
{
    Registry,
    Prospective
};

struct PluginCapabilityProvider
{
    QString capabilityId;
    QVersionNumber version;
    QString providerId;
    quint64 generation = 0;
    PluginCapabilityAvailability availability = PluginCapabilityAvailability::Unavailable;
    PluginCapabilityProviderOrigin origin = PluginCapabilityProviderOrigin::Registry;
};

enum class PluginCapabilityResolutionFailure
{
    None,
    InvalidRequirement,
    Missing,
    Incompatible,
    NotStarted
};

struct PluginCapabilityResolution
{
    bool resolved = false;
    PluginCapabilityResolutionFailure failure = PluginCapabilityResolutionFailure::None;
    PluginCapabilityProvider provider;
    QList<PluginCapabilityProvider> compatibleProviders;
    QString diagnostic;
};

class PluginCapabilityRegistry
{
public:
    bool stageGeneration(const QString& providerId,
                         quint64 generation,
                         const QList<PluginCapabilityProvision>& provisions);
    bool commitGeneration(const QString& providerId, quint64 generation);
    bool restoreGeneration(const QString& providerId, quint64 generation);
    bool deactivateGeneration(const QString& providerId, quint64 generation);
    bool removeGeneration(const QString& providerId, quint64 generation);

    PluginCapabilityResolution resolve(
        const PluginCapabilityRequirement& requirement) const;
    PluginCapabilityResolution resolveForPlanning(
        const PluginCapabilityRequirement& requirement,
        const QList<PluginCapabilityProvider>& prospectiveProviders) const;
    QList<PluginCapabilityProvider> providers(const QString& capabilityId = {}) const;
    QList<PluginCapabilityProvider> startedProviders() const;

private:
    struct GenerationRecord
    {
        QString providerId;
        quint64 generation = 0;
        QList<PluginCapabilityProvision> provisions;
        PluginCapabilityAvailability availability = PluginCapabilityAvailability::Staged;
        bool committed = false;
    };

    QList<GenerationRecord> m_generations;
};

#endif // PLUGINCAPABILITYREGISTRY_H
