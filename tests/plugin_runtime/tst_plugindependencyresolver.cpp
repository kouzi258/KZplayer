#include "capabilitybindingplanner.h"
#include "plugincapabilityregistry.h"
#include "plugindependencyresolver.h"

#include <QTest>

class PluginDependencyResolverTest final : public QObject
{
    Q_OBJECT

private slots:
    void blankRequirementCannotSelectAnUnrelatedProvider();
    void onlyStartedGenerationResolvesAtRuntime();
    void duplicateStageCannotRewriteStartedGeneration();
    void committedGenerationCanBeRestoredAtomically();
    void invalidGenerationRestoreIsRejected();
    void atomicPartialGenerationCannotCommit();
    void removeGenerationErasesResolutionHistory();
    void removeGenerationRejectsLiveGenerations();
    void unavailableProspectiveCandidateIsIgnored();
    void foreignProspectiveCandidateIsIgnored();
    void plannerRejectsEmptyAndDuplicateDescriptors();
    void runtimeResolutionSelectsDeterministically();
    void stagedRegistryProviderDoesNotSatisfyPlan();
    void startedRegistryProviderSatisfiesPlan();
    void missingRequiredCapabilityInvalidatesPlan();
    void requiredRejectionPreservesCapabilityId();
    void unrelatedPluginSurvivesMissingRequiredFailure();
    void rejectedProspectiveProviderRejectsDependentConsumer();
    void optionalRejectedProviderDoesNotRejectConsumer();
    void rejectedPreferredProspectiveFallsBackToLowerVersion();
    void rejectedPreferredProspectiveFallsBackToStartedProvider();
    void stalePreferredSelectionAppearsOnlyInBindingHistory();
    void requiredConsumerRejectedWhenAllCompatibleProvidersAreRejected();
    void fallbackCreatesCycleOnLaterFixedPointRound();
    void missingOptionalCapabilityCreatesNoEdge();
    void incompatibleRequiredCapabilityHasDistinctDiagnostic();
    void discoveredProviderStartsBeforeConsumer();
    void prospectiveSelectionUsesVersionThenProviderId();
    void independentPluginsHaveDeterministicOrders();
    void cycleReportsCompleteDeterministicPath();
    void branchingSccReportsCompleteClosedPath();
    void multipleIndependentCyclesAreAllRejected();
    void selfLoopIsRejectedWithoutAffectingUnrelatedPlugin();
    void identicalStartedAndProspectiveCandidateIsDeduplicated();
    void legacyPluginDependencyUsesCompatibilityAdapter();
    void sortForLoadAcceptsAlreadyAvailableLegacyDependency();
    void sortForLoadNeverAppendsUnresolvedPlugin();
    void sortForLoadReturnsValidSubset();
};

namespace
{
PluginMetadata pluginMetadata(const QString& id)
{
    PluginMetadata metadata;
    metadata.id = id;
    metadata.valid = true;
    return metadata;
}

bool hasDiagnostic(const QList<PluginDependencyDiagnostic>& diagnostics,
                   const QString& pluginId,
                   const QString& text)
{
    for (const PluginDependencyDiagnostic& diagnostic : diagnostics)
    {
        if ((pluginId.isEmpty() || diagnostic.pluginId == pluginId)
            && diagnostic.message.contains(text, Qt::CaseInsensitive))
        {
            return true;
        }
    }
    return false;
}

bool hasHistory(const QList<PluginBindingHistoryEntry>& history,
                const QString& pluginId,
                const QString& text)
{
    for (const PluginBindingHistoryEntry& entry : history)
    {
        if ((pluginId.isEmpty() || entry.pluginId == pluginId)
            && entry.message.contains(text, Qt::CaseInsensitive))
        {
            return true;
        }
    }
    return false;
}

int diagnosticCountForCapability(
    const QList<PluginDependencyDiagnostic>& diagnostics,
    const QString& capabilityId)
{
    int count = 0;
    for (const PluginDependencyDiagnostic& diagnostic : diagnostics)
    {
        if (diagnostic.capabilityId == capabilityId)
        {
            ++count;
        }
    }
    return count;
}

bool isRejected(const PluginDependencyPlan& plan, const QString& pluginId)
{
    for (const PluginDependencyRejection& rejection : plan.rejections)
    {
        if (rejection.pluginId == pluginId)
        {
            return true;
        }
    }
    return false;
}

bool rejectionContains(const PluginDependencyPlan& plan,
                       const QString& pluginId,
                       const QString& text)
{
    for (const PluginDependencyRejection& rejection : plan.rejections)
    {
        if (rejection.pluginId != pluginId)
        {
            continue;
        }
        for (const PluginDependencyRejectionReason& reason : rejection.reasons)
        {
            if (reason.message.contains(text, Qt::CaseInsensitive))
            {
                return true;
            }
        }
    }
    return false;
}

bool rejectionHasCapability(const PluginDependencyPlan& plan,
                            const QString& pluginId,
                            const QString& capabilityId)
{
    for (const PluginDependencyRejection& rejection : plan.rejections)
    {
        if (rejection.pluginId != pluginId)
        {
            continue;
        }
        for (const PluginDependencyRejectionReason& reason : rejection.reasons)
        {
            if (reason.capabilityId == capabilityId)
            {
                return true;
            }
        }
    }
    return false;
}

void stageAndCommit(PluginCapabilityRegistry* registry,
                    const QString& capabilityId,
                    const QVersionNumber& version,
                    const QString& providerId,
                    quint64 generation)
{
    QVERIFY(registry);
    QVERIFY(registry->stageGeneration(providerId,
                                      generation,
                                      {{capabilityId, version}}));
    QVERIFY(registry->commitGeneration(providerId, generation));
}
}

void PluginDependencyResolverTest::blankRequirementCannotSelectAnUnrelatedProvider()
{
    PluginCapabilityRegistry registry;
    stageAndCommit(&registry, "music.catalog", QVersionNumber(1, 1), "catalog", 1);
    // The registry can enumerate all providers with an empty filter. A
    // capability requirement must always refer to a specific capability.
    QCOMPARE(registry.providers().size(), 1);
    for (const auto& name : {QString(), QStringLiteral("  ")})
    {
        const PluginCapabilityRequirement requirement{name, QStringLiteral(">=1.0 <2.0"), true};
        const auto runtime = registry.resolve(requirement);
        const auto plan = registry.resolveForPlanning(requirement, {});
        QCOMPARE(runtime.failure, PluginCapabilityResolutionFailure::InvalidRequirement);
        QCOMPARE(plan.failure, runtime.failure);
        QVERIFY(!runtime.resolved && !plan.resolved);
        QVERIFY(runtime.compatibleProviders.isEmpty() && plan.compatibleProviders.isEmpty());
    }
}

void PluginDependencyResolverTest::onlyStartedGenerationResolvesAtRuntime()
{
    PluginCapabilityRegistry registry;
    const PluginCapabilityRequirement requirement{
        QStringLiteral("host.media-actions"),
        QStringLiteral(">=1.0 <2.0"),
        true
    };

    QVERIFY(registry.stageGeneration(
        QStringLiteral("host"),
        7,
        {{QStringLiteral("host.media-actions"), QVersionNumber(1, 4, 0)}}));
    QCOMPARE(registry.resolve(requirement).failure,
             PluginCapabilityResolutionFailure::NotStarted);

    QVERIFY(registry.commitGeneration(QStringLiteral("host"), 7));
    QVERIFY(registry.stageGeneration(
        QStringLiteral("host"),
        8,
        {{QStringLiteral("host.media-actions"), QVersionNumber(1, 5, 0)}}));

    const PluginCapabilityResolution beforeCommit = registry.resolve(requirement);
    QVERIFY(beforeCommit.resolved);
    QCOMPARE(beforeCommit.provider.generation, quint64(7));
    QVERIFY(!registry.commitGeneration(QStringLiteral("host"), 99));
    QCOMPARE(registry.resolve(requirement).provider.generation, quint64(7));

    QVERIFY(registry.commitGeneration(QStringLiteral("host"), 8));
    QCOMPARE(registry.resolve(requirement).provider.generation, quint64(8));
    QVERIFY(registry.deactivateGeneration(QStringLiteral("host"), 8));
    QCOMPARE(registry.resolve(requirement).failure,
             PluginCapabilityResolutionFailure::NotStarted);
}

void PluginDependencyResolverTest::duplicateStageCannotRewriteStartedGeneration()
{
    PluginCapabilityRegistry registry;
    const QList<PluginCapabilityProvision> provisions{
        {QStringLiteral("music.catalog"), QVersionNumber(1, 0, 0)},
        {QStringLiteral("music.preview"), QVersionNumber(1, 1, 0)}
    };
    QVERIFY(registry.stageGeneration(QStringLiteral("provider"), 5, provisions));
    QVERIFY(registry.commitGeneration(QStringLiteral("provider"), 5));

    QVERIFY(registry.stageGeneration(QStringLiteral("provider"), 5, provisions));
    QVERIFY(registry.commitGeneration(QStringLiteral("provider"), 5));
    QVERIFY(!registry.stageGeneration(
        QStringLiteral("provider"),
        5,
        {{QStringLiteral("music.catalog"), QVersionNumber(2, 0, 0)}}));

    const QList<PluginCapabilityProvider> exactStarted =
        registry.providers(QStringLiteral("music.catalog"));
    QCOMPARE(exactStarted.size(), 1);
    QCOMPARE(exactStarted.first().availability,
             PluginCapabilityAvailability::Started);

    const PluginCapabilityResolution resolution = registry.resolve({
        QStringLiteral("music.catalog"), QStringLiteral("1.0.0"), true
    });
    QVERIFY(resolution.resolved);
    QCOMPARE(resolution.provider.version, QVersionNumber(1, 0, 0));
    QCOMPARE(resolution.provider.availability,
             PluginCapabilityAvailability::Started);
}

void PluginDependencyResolverTest::committedGenerationCanBeRestoredAtomically()
{
    PluginCapabilityRegistry registry;
    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(1, 0, 0),
                   QStringLiteral("provider"),
                   1);
    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(2, 0, 0),
                   QStringLiteral("provider"),
                   2);
    QCOMPARE(registry.resolve({QStringLiteral("music.catalog"),
                               QStringLiteral("*"), true}).provider.generation,
             quint64(2));

    QVERIFY(registry.restoreGeneration(QStringLiteral("provider"), 1));
    QCOMPARE(registry.resolve({QStringLiteral("music.catalog"),
                               QStringLiteral("*"), true}).provider.generation,
             quint64(1));
    const QList<PluginCapabilityProvider> providers = registry.providers(
        QStringLiteral("music.catalog"));
    QCOMPARE(providers.size(), 2);
    for (const PluginCapabilityProvider& provider : providers)
    {
        QCOMPARE(provider.availability,
                 provider.generation == 1
                     ? PluginCapabilityAvailability::Started
                     : PluginCapabilityAvailability::Unavailable);
    }
}

void PluginDependencyResolverTest::invalidGenerationRestoreIsRejected()
{
    PluginCapabilityRegistry registry;
    QVERIFY(registry.stageGeneration(
        QStringLiteral("provider"),
        1,
        {{QStringLiteral("music.catalog"), QVersionNumber(1, 0, 0)}}));
    QVERIFY(!registry.restoreGeneration(QStringLiteral("provider"), 1));
    QVERIFY(registry.deactivateGeneration(QStringLiteral("provider"), 1));
    QVERIFY(!registry.restoreGeneration(QStringLiteral("provider"), 1));
    QVERIFY(!registry.restoreGeneration(QStringLiteral("provider"), 99));

    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(2, 0, 0),
                   QStringLiteral("provider"),
                   2);
    QVERIFY(!registry.restoreGeneration(QStringLiteral("provider"), 2));
    QCOMPARE(registry.resolve({QStringLiteral("music.catalog"),
                               QStringLiteral("*"), true}).provider.generation,
             quint64(2));
}

void PluginDependencyResolverTest::atomicPartialGenerationCannotCommit()
{
    PluginCapabilityRegistry registry;
    QVERIFY(!registry.stageGeneration(
        QStringLiteral("provider"),
        8,
        {{QStringLiteral("music.catalog"), QVersionNumber(1, 0, 0)},
         {QString(), QVersionNumber(1, 0, 0)}}));
    QVERIFY(!registry.commitGeneration(QStringLiteral("provider"), 8));
    QVERIFY(registry.providers().isEmpty());
}

void PluginDependencyResolverTest::removeGenerationErasesResolutionHistory()
{
    PluginCapabilityRegistry registry;
    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(1, 0, 0),
                   QStringLiteral("provider"),
                   3);
    QVERIFY(registry.deactivateGeneration(QStringLiteral("provider"), 3));
    QVERIFY(registry.removeGeneration(QStringLiteral("provider"), 3));
    QVERIFY(registry.providers().isEmpty());
    QVERIFY(!registry.resolve({QStringLiteral("music.catalog"),
                               QStringLiteral("1.0.0"),
                               true}).resolved);

    QVERIFY(registry.stageGeneration(
        QStringLiteral("provider"),
        3,
        {{QStringLiteral("music.catalog"), QVersionNumber(2, 0, 0)}}));
    QVERIFY(registry.commitGeneration(QStringLiteral("provider"), 3));
    QCOMPARE(registry.resolve({QStringLiteral("music.catalog"),
                               QStringLiteral("2.0.0"),
                               true}).provider.version,
             QVersionNumber(2, 0, 0));
}

void PluginDependencyResolverTest::removeGenerationRejectsLiveGenerations()
{
    PluginCapabilityRegistry registry;
    QVERIFY(registry.stageGeneration(
        QStringLiteral("staged"),
        1,
        {{QStringLiteral("music.staged"), QVersionNumber(1, 0, 0)}}));
    QVERIFY(!registry.removeGeneration(QStringLiteral("staged"), 1));

    stageAndCommit(&registry,
                   QStringLiteral("music.started"),
                   QVersionNumber(1, 0, 0),
                   QStringLiteral("started"),
                   1);
    QVERIFY(!registry.removeGeneration(QStringLiteral("started"), 1));

    QVERIFY(registry.deactivateGeneration(QStringLiteral("staged"), 1));
    QVERIFY(registry.removeGeneration(QStringLiteral("staged"), 1));
    QVERIFY(registry.deactivateGeneration(QStringLiteral("started"), 1));
    QVERIFY(registry.removeGeneration(QStringLiteral("started"), 1));
}

void PluginDependencyResolverTest::unavailableProspectiveCandidateIsIgnored()
{
    PluginCapabilityRegistry registry;
    const PluginCapabilityRequirement requirement{
        QStringLiteral("music.catalog"), QStringLiteral("1.0.0"), true
    };
    const PluginCapabilityProvider unavailable{
        QStringLiteral("music.catalog"),
        QVersionNumber(1, 0, 0),
        QStringLiteral("provider"),
        1,
        PluginCapabilityAvailability::Unavailable,
        PluginCapabilityProviderOrigin::Prospective
    };

    const PluginCapabilityResolution resolution = registry.resolveForPlanning(
        requirement, {unavailable});
    QVERIFY(!resolution.resolved);
    QCOMPARE(resolution.failure, PluginCapabilityResolutionFailure::Missing);

    const CapabilityBindingPlannerResult plan = CapabilityBindingPlanner::build(
        {{QStringLiteral("consumer"), {requirement}}},
        registry,
        {unavailable});
    QVERIFY(plan.rejections.contains(QStringLiteral("consumer")));
    QVERIFY(plan.dependencies.value(QStringLiteral("consumer")).isEmpty());
    QVERIFY(plan.startOrder.isEmpty());
}

void PluginDependencyResolverTest::foreignProspectiveCandidateIsIgnored()
{
    PluginCapabilityRegistry registry;
    const PluginCapabilityRequirement requirement{
        QStringLiteral("music.catalog"), QStringLiteral("1.0.0"), true
    };
    const PluginCapabilityProvider foreign{
        QStringLiteral("music.catalog"),
        QVersionNumber(1, 0, 0),
        QStringLiteral("not-in-plan"),
        1,
        PluginCapabilityAvailability::Staged,
        PluginCapabilityProviderOrigin::Prospective
    };

    const CapabilityBindingPlannerResult rejected = CapabilityBindingPlanner::build(
        {{QStringLiteral("consumer"), {requirement}}},
        registry,
        {foreign});
    QVERIFY(rejected.rejections.contains(QStringLiteral("consumer")));
    QVERIFY(rejected.dependencies.value(QStringLiteral("consumer")).isEmpty());

    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(1, 0, 0),
                   QStringLiteral("external-host"),
                   1);
    const CapabilityBindingPlannerResult resolved = CapabilityBindingPlanner::build(
        {{QStringLiteral("consumer"), {requirement}}},
        registry,
        {foreign});
    QVERIFY(resolved.rejections.isEmpty());
    QCOMPARE(resolved.startOrder, QStringList({QStringLiteral("consumer")}));
    QVERIFY(resolved.dependencies.value(QStringLiteral("consumer")).isEmpty());
}

void PluginDependencyResolverTest::plannerRejectsEmptyAndDuplicateDescriptors()
{
    const CapabilityBindingPlannerResult plan = CapabilityBindingPlanner::build(
        {{QString(), {}},
         {QStringLiteral("duplicate"), {}},
         {QStringLiteral("zeta"), {}},
         {QStringLiteral("duplicate"), {}},
         {QStringLiteral("alpha"), {}}},
        PluginCapabilityRegistry(),
        {});

    QVERIFY(plan.rejections.contains(QStringLiteral("<invalid-plugin>")));
    QVERIFY(plan.rejections.contains(QStringLiteral("duplicate")));
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("alpha"), QStringLiteral("zeta")}));
    QCOMPARE(plan.stopOrder,
             QStringList({QStringLiteral("zeta"), QStringLiteral("alpha")}));
}

void PluginDependencyResolverTest::runtimeResolutionSelectsDeterministically()
{
    PluginCapabilityRegistry registry;
    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(1, 9, 0),
                   QStringLiteral("provider-low"),
                   1);
    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(2, 0, 0),
                   QStringLiteral("provider-z"),
                   1);
    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(2, 0, 0),
                   QStringLiteral("provider-a"),
                   1);

    const PluginCapabilityResolution resolution = registry.resolve({
        QStringLiteral("music.catalog"),
        QStringLiteral(">=1.0 <3.0"),
        true
    });

    QVERIFY(resolution.resolved);
    QCOMPARE(resolution.provider.providerId, QStringLiteral("provider-a"));
    QCOMPARE(resolution.provider.version, QVersionNumber(2, 0, 0));
    QCOMPARE(resolution.compatibleProviders.size(), 3);
    QVERIFY(resolution.diagnostic.contains(QStringLiteral("selected 'provider-a'")));
}

void PluginDependencyResolverTest::stagedRegistryProviderDoesNotSatisfyPlan()
{
    PluginCapabilityRegistry registry;
    QVERIFY(registry.stageGeneration(
        QStringLiteral("host"),
        4,
        {{QStringLiteral("host.media-actions"), QVersionNumber(1, 0, 0)}}));

    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("host.media-actions"),
                                  QStringLiteral("1.0.0"),
                                  true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer}, registry);

    QVERIFY(!plan.valid);
    QVERIFY(plan.startOrder.isEmpty());
    QVERIFY(hasDiagnostic(plan.diagnostics,
                          QStringLiteral("consumer"),
                          QStringLiteral("no Started or discovered provider")));
}

void PluginDependencyResolverTest::startedRegistryProviderSatisfiesPlan()
{
    PluginCapabilityRegistry registry;
    stageAndCommit(&registry,
                   QStringLiteral("host.media-actions"),
                   QVersionNumber(1, 0, 0),
                   QStringLiteral("host"),
                   4);

    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("host.media-actions"),
                                  QStringLiteral("1.0.0"),
                                  true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer}, registry);

    QVERIFY(plan.valid);
    QCOMPARE(plan.startOrder, QStringList({QStringLiteral("consumer")}));
    QCOMPARE(plan.stopOrder, plan.startOrder);
}

void PluginDependencyResolverTest::missingRequiredCapabilityInvalidatesPlan()
{
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("host.media-actions"),
                                  QStringLiteral(">=1.0 <2.0"),
                                  true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QVERIFY(plan.startOrder.isEmpty());
    QVERIFY(plan.stopOrder.isEmpty());
    QVERIFY(hasDiagnostic(plan.diagnostics,
                          QStringLiteral("consumer"),
                          QStringLiteral("Missing required capability")));
}

void PluginDependencyResolverTest::requiredRejectionPreservesCapabilityId()
{
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("host.media-actions"),
                                  QStringLiteral("1.0.0"), true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer}, PluginCapabilityRegistry());

    QVERIFY(rejectionHasCapability(plan,
                                   QStringLiteral("consumer"),
                                   QStringLiteral("host.media-actions")));
    QCOMPARE(diagnosticCountForCapability(plan.diagnostics,
                                          QStringLiteral("host.media-actions")),
             1);
}

void PluginDependencyResolverTest::unrelatedPluginSurvivesMissingRequiredFailure()
{
    PluginMetadata rejected = pluginMetadata(QStringLiteral("rejected"));
    rejected.requirements.append({QStringLiteral("missing.capability"),
                                  QStringLiteral("1.0.0"),
                                  true});
    const PluginMetadata unrelated = pluginMetadata(QStringLiteral("unrelated"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {unrelated, rejected}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("unrelated")}));
    QCOMPARE(plan.stopOrder, plan.startOrder);
    QVERIFY(isRejected(plan, QStringLiteral("rejected")));
    QVERIFY(!isRejected(plan, QStringLiteral("unrelated")));
}

void PluginDependencyResolverTest::rejectedProspectiveProviderRejectsDependentConsumer()
{
    PluginMetadata provider = pluginMetadata(QStringLiteral("provider"));
    provider.providedCapabilities.append({QStringLiteral("music.catalog"),
                                          QVersionNumber(1, 0, 0)});
    provider.requirements.append({QStringLiteral("host.missing"),
                                  QStringLiteral("1.0.0"),
                                  true});

    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.catalog"),
                                  QStringLiteral("1.0.0"),
                                  true});
    const PluginMetadata unrelated = pluginMetadata(QStringLiteral("unrelated"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer, unrelated, provider}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("unrelated")}));
    QVERIFY(isRejected(plan, QStringLiteral("provider")));
    QVERIFY(isRejected(plan, QStringLiteral("consumer")));
    QVERIFY(rejectionContains(plan,
                              QStringLiteral("consumer"),
                              QStringLiteral("provider 'provider' was rejected")));
}

void PluginDependencyResolverTest::optionalRejectedProviderDoesNotRejectConsumer()
{
    PluginMetadata provider = pluginMetadata(QStringLiteral("provider"));
    provider.providedCapabilities.append({QStringLiteral("music.preview"),
                                          QVersionNumber(1, 0, 0)});
    provider.requirements.append({QStringLiteral("host.missing"),
                                  QStringLiteral("1.0.0"), true});

    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.preview"),
                                  QStringLiteral("1.0.0"), false});
    const PluginMetadata unrelated = pluginMetadata(QStringLiteral("unrelated"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {provider, unrelated, consumer}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("consumer"),
                          QStringLiteral("unrelated")}));
    QCOMPARE(plan.stopOrder,
             QStringList({QStringLiteral("unrelated"),
                          QStringLiteral("consumer")}));
    QVERIFY(isRejected(plan, QStringLiteral("provider")));
    QVERIFY(!isRejected(plan, QStringLiteral("consumer")));
    QVERIFY(!isRejected(plan, QStringLiteral("unrelated")));
    QVERIFY(!hasDiagnostic(plan.diagnostics,
                           QStringLiteral("consumer"),
                           QStringLiteral("Optional capability 'music.preview' was unbound")));
    QVERIFY(hasHistory(plan.bindingHistory,
                       QStringLiteral("consumer"),
                       QStringLiteral("Optional capability 'music.preview' was unbound")));
}

void PluginDependencyResolverTest::rejectedPreferredProspectiveFallsBackToLowerVersion()
{
    PluginMetadata high = pluginMetadata(QStringLiteral("high"));
    high.providedCapabilities.append({QStringLiteral("music.catalog"),
                                      QVersionNumber(2, 0, 0)});
    high.requirements.append({QStringLiteral("host.missing"),
                              QStringLiteral("1.0.0"), true});

    PluginMetadata low = pluginMetadata(QStringLiteral("low"));
    low.providedCapabilities.append({QStringLiteral("music.catalog"),
                                     QVersionNumber(1, 5, 0)});
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.catalog"),
                                  QStringLiteral(">=1.0 <3.0"), true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer, low, high}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QVERIFY(isRejected(plan, QStringLiteral("high")));
    QVERIFY(!isRejected(plan, QStringLiteral("consumer")));
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("low"),
                          QStringLiteral("consumer")}));
    QVERIFY(!hasDiagnostic(plan.diagnostics,
                           QStringLiteral("consumer"),
                           QStringLiteral("fell back to 'low' version 1.5.0")));
    QVERIFY(hasHistory(plan.bindingHistory,
                       QStringLiteral("consumer"),
                       QStringLiteral("fell back to 'low' version 1.5.0")));
}

void PluginDependencyResolverTest::rejectedPreferredProspectiveFallsBackToStartedProvider()
{
    PluginCapabilityRegistry registry;
    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(1, 2, 0),
                   QStringLiteral("host"),
                   9);

    PluginMetadata high = pluginMetadata(QStringLiteral("high"));
    high.providedCapabilities.append({QStringLiteral("music.catalog"),
                                      QVersionNumber(2, 0, 0)});
    high.requirements.append({QStringLiteral("host.missing"),
                              QStringLiteral("1.0.0"), true});
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.catalog"),
                                  QStringLiteral(">=1.0 <3.0"), true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {high, consumer}, registry);

    QVERIFY(!plan.valid);
    QVERIFY(isRejected(plan, QStringLiteral("high")));
    QVERIFY(!isRejected(plan, QStringLiteral("consumer")));
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("consumer")}));
    QVERIFY(!hasDiagnostic(plan.diagnostics,
                           QStringLiteral("consumer"),
                           QStringLiteral("fell back to 'host' version 1.2.0")));
    QVERIFY(hasHistory(plan.bindingHistory,
                       QStringLiteral("consumer"),
                       QStringLiteral("fell back to 'host' version 1.2.0")));
}

void PluginDependencyResolverTest::stalePreferredSelectionAppearsOnlyInBindingHistory()
{
    PluginMetadata rejected = pluginMetadata(QStringLiteral("preferred"));
    rejected.providedCapabilities.append({QStringLiteral("music.catalog"),
                                          QVersionNumber(3, 0, 0)});
    rejected.requirements.append({QStringLiteral("host.missing"),
                                  QStringLiteral("1.0.0"), true});

    PluginMetadata fallback = pluginMetadata(QStringLiteral("fallback"));
    fallback.providedCapabilities.append({QStringLiteral("music.catalog"),
                                          QVersionNumber(2, 0, 0)});
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.catalog"),
                                  QStringLiteral(">=1.0 <4.0"), true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer, fallback, rejected}, PluginCapabilityRegistry());

    QVERIFY(!hasDiagnostic(plan.diagnostics,
                           QStringLiteral("consumer"),
                           QStringLiteral("preferred")));
    QVERIFY(hasHistory(plan.bindingHistory,
                       QStringLiteral("consumer"),
                       QStringLiteral("Provider 'preferred' was rejected")));
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("fallback"),
                          QStringLiteral("consumer")}));
}

void PluginDependencyResolverTest::requiredConsumerRejectedWhenAllCompatibleProvidersAreRejected()
{
    auto rejectedProvider = [](const QString& id, const QVersionNumber& version) {
        PluginMetadata metadata = pluginMetadata(id);
        metadata.providedCapabilities.append({QStringLiteral("music.catalog"), version});
        metadata.requirements.append({QStringLiteral("host.missing"),
                                      QStringLiteral("1.0.0"), true});
        return metadata;
    };

    const PluginMetadata high = rejectedProvider(QStringLiteral("high"),
                                                  QVersionNumber(2, 0, 0));
    const PluginMetadata low = rejectedProvider(QStringLiteral("low"),
                                                 QVersionNumber(1, 0, 0));
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.catalog"),
                                  QStringLiteral(">=1.0 <3.0"), true});
    const PluginMetadata unrelated = pluginMetadata(QStringLiteral("unrelated"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer, unrelated, low, high}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QVERIFY(isRejected(plan, QStringLiteral("high")));
    QVERIFY(isRejected(plan, QStringLiteral("low")));
    QVERIFY(isRejected(plan, QStringLiteral("consumer")));
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("unrelated")}));
    QVERIFY(rejectionContains(plan,
                              QStringLiteral("consumer"),
                              QStringLiteral("All compatible providers")));
}

void PluginDependencyResolverTest::fallbackCreatesCycleOnLaterFixedPointRound()
{
    PluginMetadata preferred = pluginMetadata(QStringLiteral("H"));
    preferred.providedCapabilities.append({QStringLiteral("cap.provider"),
                                           QVersionNumber(2, 0, 0)});
    preferred.requirements.append({QStringLiteral("host.missing"),
                                   QStringLiteral("1.0.0"), true});

    PluginMetadata alpha = pluginMetadata(QStringLiteral("A"));
    alpha.providedCapabilities.append({QStringLiteral("cap.A"),
                                       QVersionNumber(1, 0, 0)});
    alpha.requirements.append({QStringLiteral("cap.provider"),
                               QStringLiteral(">=1.0 <3.0"), true});

    PluginMetadata beta = pluginMetadata(QStringLiteral("B"));
    beta.providedCapabilities.append({QStringLiteral("cap.provider"),
                                      QVersionNumber(1, 0, 0)});
    beta.requirements.append({QStringLiteral("cap.A"),
                              QStringLiteral("1.0.0"), true});

    const PluginMetadata unrelated = pluginMetadata(QStringLiteral("unrelated"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {unrelated, beta, preferred, alpha}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QVERIFY(isRejected(plan, QStringLiteral("H")));
    QVERIFY(isRejected(plan, QStringLiteral("A")));
    QVERIFY(isRejected(plan, QStringLiteral("B")));
    QVERIFY(!isRejected(plan, QStringLiteral("unrelated")));
    QCOMPARE(plan.cycles,
             QList<QStringList>({
                 QStringList({QStringLiteral("A"),
                              QStringLiteral("B"),
                              QStringLiteral("A")})
             }));
    QCOMPARE(plan.cycle, plan.cycles.first());
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("unrelated")}));
    QCOMPARE(plan.stopOrder, plan.startOrder);
    QVERIFY(!hasDiagnostic(plan.diagnostics,
                           QStringLiteral("A"),
                           QStringLiteral("fell back to 'B' version 1.0.0")));
    QVERIFY(hasHistory(plan.bindingHistory,
                       QStringLiteral("A"),
                       QStringLiteral("fell back to 'B' version 1.0.0")));
}

void PluginDependencyResolverTest::missingOptionalCapabilityCreatesNoEdge()
{
    PluginMetadata alpha = pluginMetadata(QStringLiteral("alpha"));
    alpha.requirements.append({QStringLiteral("host.optional-preview"),
                               QStringLiteral("*"),
                               false});
    const PluginMetadata beta = pluginMetadata(QStringLiteral("beta"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {beta, alpha}, PluginCapabilityRegistry());

    QVERIFY(plan.valid);
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("alpha"), QStringLiteral("beta")}));
    QCOMPARE(plan.stopOrder,
             QStringList({QStringLiteral("beta"), QStringLiteral("alpha")}));
    QCOMPARE(diagnosticCountForCapability(plan.diagnostics,
                                          QStringLiteral("host.optional-preview")),
             0);
}

void PluginDependencyResolverTest::incompatibleRequiredCapabilityHasDistinctDiagnostic()
{
    PluginCapabilityRegistry registry;
    stageAndCommit(&registry,
                   QStringLiteral("host.media-actions"),
                   QVersionNumber(2, 0, 0),
                   QStringLiteral("host"),
                   1);

    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("host.media-actions"),
                                  QStringLiteral(">=1.0 <2.0"),
                                  true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer}, registry);

    QVERIFY(!plan.valid);
    QVERIFY(hasDiagnostic(plan.diagnostics,
                          QStringLiteral("consumer"),
                          QStringLiteral("Incompatible required capability")));
    QVERIFY(!hasDiagnostic(plan.diagnostics,
                           QStringLiteral("consumer"),
                           QStringLiteral("Missing required capability")));
}

void PluginDependencyResolverTest::discoveredProviderStartsBeforeConsumer()
{
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.catalog"),
                                  QStringLiteral(">=1.0 <2.0"),
                                  true});

    PluginMetadata provider = pluginMetadata(QStringLiteral("provider"));
    provider.providedCapabilities.append({QStringLiteral("music.catalog"),
                                          QVersionNumber(1, 2, 0)});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer, provider}, PluginCapabilityRegistry());

    QVERIFY(plan.valid);
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("provider"),
                          QStringLiteral("consumer")}));
    QCOMPARE(plan.stopOrder,
             QStringList({QStringLiteral("consumer"),
                          QStringLiteral("provider")}));
    QVERIFY(!PluginCapabilityRegistry().resolve(consumer.requirements.first()).resolved);
}

void PluginDependencyResolverTest::prospectiveSelectionUsesVersionThenProviderId()
{
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.catalog"),
                                  QStringLiteral(">=1.0 <3.0"),
                                  true});

    PluginMetadata low = pluginMetadata(QStringLiteral("provider-low"));
    low.providedCapabilities.append({QStringLiteral("music.catalog"),
                                     QVersionNumber(1, 9, 0)});
    PluginMetadata highZ = pluginMetadata(QStringLiteral("provider-z"));
    highZ.providedCapabilities.append({QStringLiteral("music.catalog"),
                                       QVersionNumber(2, 0, 0)});
    PluginMetadata highA = pluginMetadata(QStringLiteral("provider-a"));
    highA.providedCapabilities.append({QStringLiteral("music.catalog"),
                                       QVersionNumber(2, 0, 0)});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer, highZ, low, highA}, PluginCapabilityRegistry());

    QVERIFY(plan.valid);
    QVERIFY(hasDiagnostic(plan.diagnostics,
                          QStringLiteral("consumer"),
                          QStringLiteral("selected 'provider-a' version 2.0.0")));
}

void PluginDependencyResolverTest::independentPluginsHaveDeterministicOrders()
{
    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {pluginMetadata(QStringLiteral("charlie")),
         pluginMetadata(QStringLiteral("alpha")),
         pluginMetadata(QStringLiteral("bravo"))},
        PluginCapabilityRegistry());

    QVERIFY(plan.valid);
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("alpha"),
                          QStringLiteral("bravo"),
                          QStringLiteral("charlie")}));
    QCOMPARE(plan.stopOrder,
             QStringList({QStringLiteral("charlie"),
                          QStringLiteral("bravo"),
                          QStringLiteral("alpha")}));
}

void PluginDependencyResolverTest::cycleReportsCompleteDeterministicPath()
{
    PluginMetadata alpha = pluginMetadata(QStringLiteral("A"));
    alpha.providedCapabilities.append({QStringLiteral("cap.A"),
                                       QVersionNumber(1, 0, 0)});
    alpha.requirements.append({QStringLiteral("cap.B"),
                               QStringLiteral("1.0.0"),
                               true});

    PluginMetadata beta = pluginMetadata(QStringLiteral("B"));
    beta.providedCapabilities.append({QStringLiteral("cap.B"),
                                      QVersionNumber(1, 0, 0)});
    beta.requirements.append({QStringLiteral("cap.C"),
                              QStringLiteral("1.0.0"),
                              true});

    PluginMetadata charlie = pluginMetadata(QStringLiteral("C"));
    charlie.providedCapabilities.append({QStringLiteral("cap.C"),
                                         QVersionNumber(1, 0, 0)});
    charlie.requirements.append({QStringLiteral("cap.A"),
                                 QStringLiteral("1.0.0"),
                                 true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {charlie, beta, alpha}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QCOMPARE(plan.cycle,
             QStringList({QStringLiteral("A"),
                          QStringLiteral("B"),
                          QStringLiteral("C"),
                          QStringLiteral("A")}));
    QVERIFY(plan.startOrder.isEmpty());
    QVERIFY(plan.stopOrder.isEmpty());
    QVERIFY(hasDiagnostic(plan.diagnostics,
                          QStringLiteral("A"),
                          QStringLiteral("A -> B -> C -> A")));
}

void PluginDependencyResolverTest::branchingSccReportsCompleteClosedPath()
{
    PluginMetadata alpha = pluginMetadata(QStringLiteral("A"));
    alpha.providedCapabilities.append({QStringLiteral("cap.A"),
                                       QVersionNumber(1, 0, 0)});
    alpha.requirements.append({QStringLiteral("cap.B"),
                               QStringLiteral("1.0.0"), true});
    alpha.requirements.append({QStringLiteral("cap.C"),
                               QStringLiteral("1.0.0"), true});

    PluginMetadata beta = pluginMetadata(QStringLiteral("B"));
    beta.providedCapabilities.append({QStringLiteral("cap.B"),
                                      QVersionNumber(1, 0, 0)});
    beta.requirements.append({QStringLiteral("cap.A"),
                              QStringLiteral("1.0.0"), true});

    PluginMetadata charlie = pluginMetadata(QStringLiteral("C"));
    charlie.providedCapabilities.append({QStringLiteral("cap.C"),
                                         QVersionNumber(1, 0, 0)});
    charlie.requirements.append({QStringLiteral("cap.A"),
                                 QStringLiteral("1.0.0"), true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {charlie, alpha, beta}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QCOMPARE(plan.cycles.size(), 1);
    QCOMPARE(plan.cycles.first(),
             QStringList({QStringLiteral("A"),
                          QStringLiteral("B"),
                          QStringLiteral("A"),
                          QStringLiteral("C"),
                          QStringLiteral("A")}));
    QVERIFY(isRejected(plan, QStringLiteral("A")));
    QVERIFY(isRejected(plan, QStringLiteral("B")));
    QVERIFY(isRejected(plan, QStringLiteral("C")));
}

void PluginDependencyResolverTest::multipleIndependentCyclesAreAllRejected()
{
    auto cyclicPlugin = [](const QString& id,
                           const QString& provided,
                           const QString& required) {
        PluginMetadata metadata = pluginMetadata(id);
        metadata.providedCapabilities.append({provided, QVersionNumber(1, 0, 0)});
        metadata.requirements.append({required, QStringLiteral("1.0.0"), true});
        return metadata;
    };

    const PluginMetadata alpha = cyclicPlugin(QStringLiteral("A"),
                                               QStringLiteral("cap.A"),
                                               QStringLiteral("cap.B"));
    const PluginMetadata beta = cyclicPlugin(QStringLiteral("B"),
                                              QStringLiteral("cap.B"),
                                              QStringLiteral("cap.A"));
    const PluginMetadata charlie = cyclicPlugin(QStringLiteral("C"),
                                                 QStringLiteral("cap.C"),
                                                 QStringLiteral("cap.D"));
    const PluginMetadata delta = cyclicPlugin(QStringLiteral("D"),
                                               QStringLiteral("cap.D"),
                                               QStringLiteral("cap.C"));
    const PluginMetadata unrelated = pluginMetadata(QStringLiteral("E"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {delta, unrelated, beta, charlie, alpha}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QCOMPARE(plan.cycles,
             QList<QStringList>({
                 QStringList({QStringLiteral("A"),
                              QStringLiteral("B"),
                              QStringLiteral("A")}),
                 QStringList({QStringLiteral("C"),
                              QStringLiteral("D"),
                              QStringLiteral("C")})
             }));
    QCOMPARE(plan.cycle, plan.cycles.first());
    QCOMPARE(plan.startOrder, QStringList({QStringLiteral("E")}));
    QCOMPARE(plan.stopOrder, plan.startOrder);
    for (const QString& rejectedId : QStringList({QStringLiteral("A"),
                                                  QStringLiteral("B"),
                                                  QStringLiteral("C"),
                                                  QStringLiteral("D")}))
    {
        QVERIFY2(isRejected(plan, rejectedId), qPrintable(rejectedId));
    }
    QVERIFY(!isRejected(plan, QStringLiteral("E")));
}

void PluginDependencyResolverTest::selfLoopIsRejectedWithoutAffectingUnrelatedPlugin()
{
    PluginMetadata self = pluginMetadata(QStringLiteral("self"));
    self.providedCapabilities.append({QStringLiteral("cap.self"),
                                      QVersionNumber(1, 0, 0)});
    self.requirements.append({QStringLiteral("cap.self"),
                              QStringLiteral("1.0.0"), true});
    const PluginMetadata unrelated = pluginMetadata(QStringLiteral("unrelated"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {unrelated, self}, PluginCapabilityRegistry());

    QVERIFY(!plan.valid);
    QCOMPARE(plan.cycles,
             QList<QStringList>({
                 QStringList({QStringLiteral("self"), QStringLiteral("self")})
             }));
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("unrelated")}));
    QVERIFY(isRejected(plan, QStringLiteral("self")));
}

void PluginDependencyResolverTest::identicalStartedAndProspectiveCandidateIsDeduplicated()
{
    PluginCapabilityRegistry registry;
    stageAndCommit(&registry,
                   QStringLiteral("music.catalog"),
                   QVersionNumber(1, 0, 0),
                   QStringLiteral("provider"),
                   0);

    PluginMetadata provider = pluginMetadata(QStringLiteral("provider"));
    provider.providedCapabilities.append({QStringLiteral("music.catalog"),
                                          QVersionNumber(1, 0, 0)});
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.requirements.append({QStringLiteral("music.catalog"),
                                  QStringLiteral("1.0.0"), true});

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {provider, consumer}, registry);

    QVERIFY(plan.valid);
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("consumer"),
                          QStringLiteral("provider")}));
    QCOMPARE(diagnosticCountForCapability(plan.diagnostics,
                                          QStringLiteral("music.catalog")),
             0);
}

void PluginDependencyResolverTest::legacyPluginDependencyUsesCompatibilityAdapter()
{
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.dependencies.append(QStringLiteral("provider"));
    const PluginMetadata provider = pluginMetadata(QStringLiteral("provider"));

    const PluginDependencyPlan plan = PluginDependencyResolver::buildPlan(
        {consumer, provider}, PluginCapabilityRegistry());

    QVERIFY(plan.valid);
    QCOMPARE(plan.startOrder,
             QStringList({QStringLiteral("provider"),
                          QStringLiteral("consumer")}));
    QVERIFY(hasDiagnostic(plan.diagnostics,
                          QStringLiteral("consumer"),
                          QStringLiteral("deprecated")));
}

void PluginDependencyResolverTest::sortForLoadAcceptsAlreadyAvailableLegacyDependency()
{
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.dependencies.append(QStringLiteral("already.started"));

    const QList<PluginMetadata> sorted = PluginDependencyResolver::sortForLoad(
        {consumer},
        QSet<QString>{QStringLiteral("already.started")});

    QCOMPARE(sorted.size(), 1);
    QCOMPARE(sorted.first().id, QStringLiteral("consumer"));
}

void PluginDependencyResolverTest::sortForLoadNeverAppendsUnresolvedPlugin()
{
    PluginMetadata consumer = pluginMetadata(QStringLiteral("consumer"));
    consumer.dependencies.append(QStringLiteral("missing"));

    const QList<PluginMetadata> sorted = PluginDependencyResolver::sortForLoad(
        {consumer}, {});

    QVERIFY(sorted.isEmpty());
}

void PluginDependencyResolverTest::sortForLoadReturnsValidSubset()
{
    PluginMetadata rejected = pluginMetadata(QStringLiteral("rejected"));
    rejected.dependencies.append(QStringLiteral("missing"));
    const PluginMetadata valid = pluginMetadata(QStringLiteral("valid"));

    const QList<PluginMetadata> sorted = PluginDependencyResolver::sortForLoad(
        {rejected, valid}, {});

    QCOMPARE(sorted.size(), 1);
    QCOMPARE(sorted.first().id, QStringLiteral("valid"));
}

QTEST_APPLESS_MAIN(PluginDependencyResolverTest)

#include "tst_plugindependencyresolver.moc"
