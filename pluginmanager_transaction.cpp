#include "pluginmanager.h"
#include "interface/IPluginWidget.h"
#include "pluginwidgethost.h"
#include <QPluginLoader>
#include <QDebug>
#include <QDir>
#include <QThread>
#include <QWidget>
#include <exception>

namespace {
bool reject(QString* error, const QString& message)
{
    if (error) *error = message;
    return false;
}
}

void PluginManager::setWidgetHost(PluginWidgetHost* host)
{
    m_widgetHost = host;
}

bool PluginManager::requirementsSatisfied(const PluginRecord& record, QString* error) const
{
    if (!dependenciesSatisfied(record.dependencies, error)) return false;
    for (const auto& requirement : record.requirements) {
        const auto resolution = m_capabilityRegistry.resolve(requirement);
        if (requirement.required && !resolution.resolved)
            return reject(error, resolution.diagnostic);
    }
    return true;
}

bool PluginManager::requestReload(const QString& id, QString* error)
{
    return enqueueReload(id, false, error);
}

bool PluginManager::enqueueReload(const QString& id, bool automatic, QString* error)
{
    if (QThread::currentThread() != thread())
        return reject(error, tr("Reload must run on the manager thread."));
    if (m_transactions.contains(id)) return true;
    const auto active = m_plugins.value(id);
    if (active.state != PluginState::Started || !active.instance)
        return reject(error, tr("Only a started plugin can be upgraded."));
    if (!qobject_cast<IPluginLifecycleParticipant*>(active.instance.data()))
        return reject(error, tr("Plugin requires a restart: lifecycle participation is missing."));
    if (hasLoadedDependents(id))
        return reject(error, tr("Stop dependent plugins before upgrading this provider."));
    for (const auto& record : m_retainedGenerations)
        if (record.id == id) return reject(error, tr("A retained generation requires an application restart."));
    // Capability consumers must not retain pointers into a retiring DLL.
    for (const auto& record : m_plugins) {
        if (record.id == id) continue;
        for (const auto& requirement : record.requirements) {
            const auto resolved = m_capabilityRegistry.resolve(requirement);
            if (resolved.resolved && resolved.provider.providerId == id)
                return reject(error, tr("Stop capability consumers before upgrading this provider."));
        }
    }
    const bool hasWidget = qobject_cast<IPluginWidget*>(active.instance.data()) != nullptr;
    if (hasWidget && (!m_widgetHost || !m_widgetHost->hasLiveGenerationObjects(id, active.artifact.generation)))
        return reject(error, tr("Plugin page is not attached to the generation-aware widget host."));

    auto tx = std::make_shared<ReloadTransaction>();
    tx->active = active;
    tx->id = m_nextTransaction++;
    tx->staged.id = id;
    tx->staged.filePath = active.filePath;
    tx->staged.artifact = m_loadCache.stage(active.filePath, id, m_nextGeneration++, error);
    if (tx->staged.artifact.cachedPath.isEmpty()) return false;
    const auto digest = tx->staged.artifact.sourceDigest;
    if (automatic && (digest == active.artifact.sourceDigest || digest == m_failedDigests.value(id))) {
        m_loadCache.removeIfCached(tx->staged.artifact.cachedPath);
        return true;
    }

    PluginUpgradeRequest request;
    request.transactionId = tx->id;
    request.pluginId = id;
    request.activeGeneration = active.artifact.generation;
    request.stagedGeneration = tx->staged.artifact.generation;
    request.participantObject = active.instance;
    request.validateActiveGeneration = [this, tx, id](QString* e) {
        const auto current = m_plugins.value(id);
        return (current.instance && current.artifact.generation == tx->active.artifact.generation
                && current.state == PluginState::Started)
            || reject(e, tr("Active plugin generation changed."));
    };
    request.callbacks.stageCandidate = [this, tx, id, hasWidget](QString* e) {
        auto& staged = tx->staged;
        const auto metadata = readPluginMetadata(staged.artifact.cachedPath);
        if (!metadata.valid || metadata.id != id)
            return reject(e, tr("Candidate metadata does not match the active plugin."));
        staged.name = metadata.name;
        staged.version = metadata.version;
        staged.description = metadata.description;
        staged.author = metadata.author;
        staged.dependencies = metadata.dependencies;
        staged.capabilities = metadata.capabilities;
        staged.metadataWarnings = metadata.warnings;
        staged.requirements = metadata.requirements;
        staged.provisions = metadata.providedCapabilities;
        staged.navigationPlacement = metadata.navigationPlacement;
        staged.defaultEnabled = metadata.defaultEnabled;
        staged.requiresSession = metadata.requiresSession;
        staged.discoveredAt = tx->active.discoveredAt;
        staged.loadedAt = QDateTime::currentDateTime();
        if (!requirementsSatisfied(staged, e)) return false;
        staged.loader = createLoader(staged.artifact.cachedPath);
        staged.instance = staged.loader->instance();
        if (!staged.instance) {
            QString diagnostic = staged.loader->errorString();
            const QString identity = QStringLiteral("%1 (generation %2)")
                .arg(id).arg(staged.artifact.generation);
            diagnostic.replace(staged.artifact.cachedPath, identity);
            diagnostic.replace(QDir::toNativeSeparators(staged.artifact.cachedPath), identity);
            return reject(e, diagnostic);
        }
        staged.plugin = qobject_cast<IBasePlugin*>(staged.instance.data());
        if (!staged.plugin || !qobject_cast<IPluginLifecycleParticipant*>(staged.instance.data()))
            return reject(e, tr("Candidate lacks the required plugin lifecycle interfaces."));
        if (hasWidget != (qobject_cast<IPluginWidget*>(staged.instance.data()) != nullptr))
            return reject(e, tr("Candidate changes the plugin widget contract."));
        if (staged.dependencies.isEmpty()) staged.dependencies = staged.plugin->dependencies();
        for (auto& dependency : staged.dependencies) dependency.detach();
        if (!requirementsSatisfied(staged, e)) return false;
        staged.plugin->setCore(m_core);
        staged.state = PluginState::Loaded;
        if (!staged.plugin->initialize()) return reject(e, tr("Candidate initialization failed."));
        staged.state = PluginState::Initialized;
        if (!staged.provisions.isEmpty()
            && !m_capabilityRegistry.stageGeneration(id, staged.artifact.generation, staged.provisions))
            return reject(e, tr("Candidate capabilities could not be staged."));
        if (hasWidget) {
            if (!m_widgetHost || !m_widgetHost->prepareForQuiesce(id, tx->active.artifact.generation))
                return reject(e, tr("Active plugin page could not be suspended."));
            tx->prepared = true;
        }
        return true;
    };
    request.callbacks.startCandidate = [tx](QString* e) {
        tx->staged.state = PluginState::Started;
        return tx->staged.plugin->startPlugin() || reject(e, QStringLiteral("Candidate start failed."));
    };
    request.callbacks.commitCandidate = [this, tx, id, hasWidget](QString* e) {
        auto& staged = tx->staged;
        if (!staged.provisions.isEmpty()
            && !m_capabilityRegistry.commitGeneration(id, staged.artifact.generation))
            return reject(e, tr("Candidate capabilities could not be committed."));
        if (hasWidget && (!m_widgetHost || !m_widgetHost->commitGeneration(
                id, staged.artifact.generation, qobject_cast<IPluginWidget*>(staged.instance.data()),
                staged.navigationPlacement))) {
            m_capabilityRegistry.removeGeneration(id, staged.artifact.generation);
            m_capabilityRegistry.restoreGeneration(id, tx->active.artifact.generation);
            return reject(e, tr("Candidate page could not be committed."));
        }
        m_capabilityRegistry.deactivateGeneration(id, tx->active.artifact.generation);
        staged.startedAt = QDateTime::currentDateTime();
        m_plugins[id] = staged;
        m_knownRecords[id] = staged;
        tx->committed = true;
        return true;
    };
    request.callbacks.stopActive = [tx](QString* e) {
        if (!tx->active.instance || !tx->active.plugin->stopPlugin())
            return reject(e, QStringLiteral("Retired plugin stop failed."));
        tx->active.state = PluginState::Stopped;
        return true;
    };
    request.callbacks.unloadActive = [this, tx, id](QString* e) {
        if (!disposeGeneration(tx->active, e)) return false;
        m_capabilityRegistry.removeGeneration(id, tx->active.artifact.generation);
        return true;
    };
    request.callbacks.rollbackCandidate = [this, tx, id](QString* e) {
        m_capabilityRegistry.removeGeneration(id, tx->staged.artifact.generation);
        return disposeGeneration(tx->staged, e);
    };
    m_transactions.insert(id, tx);
    emit activeToolProviderChanged(id, nullptr);
    if (m_supervisor->requestUpgrade(request)) return true;
    m_transactions.remove(id);
    emit activeToolProviderChanged(id, active.instance.data());
    m_loadCache.removeIfCached(tx->staged.artifact.cachedPath);
    return reject(error, tr("Upgrade request was rejected."));
}

bool PluginManager::disposeGeneration(PluginRecord& record, QString* error)
{
    try {
        if (record.instance && record.plugin && !record.cleaned) {
            if (record.state == PluginState::Started || record.state == PluginState::Failed) {
                if (!record.plugin->stopPlugin()) return reject(error, tr("Plugin stop failed; DLL retained."));
                record.state = PluginState::Stopped;
            }
            auto* participant = qobject_cast<IPluginLifecycleParticipant*>(record.instance.data());
            if (participant && participant->pendingOperationCount() != 0)
                return reject(error, tr("Plugin still has pending work; DLL retained."));
            auto* widget = qobject_cast<IPluginWidget*>(record.instance.data());
            QPointer<QWidget> page = widget ? widget->widget() : nullptr;
            record.plugin->cleanup();
            if (page) return reject(error, tr("Plugin page survived cleanup; DLL retained."));
            record.cleaned = true;
        }
        if (record.loader) {
            if (record.loader->isLoaded() && !record.loader->unload())
                return reject(error, record.loader->errorString());
            delete record.loader;
        }
        record.loader = nullptr;
        record.plugin = nullptr;
        record.instance = nullptr;
        m_loadCache.removeIfCached(record.artifact.cachedPath);
        record.artifact.cachedPath.clear();
        return true;
    } catch (const std::exception& exception) {
        return reject(error, QString::fromUtf8(exception.what()));
    } catch (...) {
        return reject(error, tr("Plugin cleanup threw; DLL retained."));
    }
}

void PluginManager::finishReload(const PluginLifecycleCompletion& completion)
{
    const auto tx = m_transactions.take(completion.pluginId);
    if (!tx) return;
    const auto id = completion.pluginId;
    if (!tx->committed) {
        if (completion.activeFinalState == PluginLifecycleState::Failed) {
            m_plugins[id].state = PluginState::Failed;
            m_capabilityRegistry.deactivateGeneration(id, tx->active.artifact.generation);
            if (m_widgetHost && tx->prepared) m_widgetHost->showFailedFallback(id, completion.error);
        } else {
            m_capabilityRegistry.restoreGeneration(id, tx->active.artifact.generation);
            if (m_widgetHost && tx->prepared) m_widgetHost->restoreGeneration(id, tx->active.artifact.generation);
        }
        if (tx->staged.loader) m_retainedGenerations.append(tx->staged);
        else m_loadCache.removeIfCached(tx->staged.artifact.cachedPath);
    } else if (tx->active.loader) {
        m_retainedGenerations.append(tx->active);
    }
    if (!completion.success) m_failedDigests[id] = tx->staged.artifact.sourceDigest;
    else m_failedDigests.remove(id);
    QString diagnostic = completion.error;
    for (const auto* record : {&tx->active, &tx->staged}) {
        if (!record->artifact.cachedPath.isEmpty()) {
            const QString identity = QStringLiteral("%1 (generation %2)").arg(id).arg(record->artifact.generation);
            diagnostic.replace(record->artifact.cachedPath, identity);
            diagnostic.replace(QDir::toNativeSeparators(record->artifact.cachedPath), identity);
        }
    }
    m_rollbackDiagnostics[id] = diagnostic;
    m_knownRecords[id] = m_plugins.value(id);
    qInfo().noquote() << "Plugin upgrade" << id << "transaction" << completion.transactionId
                      << "committed" << tx->committed << "success" << completion.success;
    QPointer<PluginManager> guard(this);
    const auto current = m_plugins.value(id);
    emit activeToolProviderChanged(id, current.state == PluginState::Started ? current.instance.data() : nullptr);
    if (!guard) return;
    emit pluginDiagnosticsChanged(id);
    if (!guard) return;
    if (completion.success) emit pluginReloaded(id);
    if (guard) emit reloadFinished(id, completion.success, diagnostic);
}

void PluginManager::shutdownTransactions()
{
    delete m_supervisor;
    m_supervisor = nullptr;
    for (const auto& tx : m_transactions) {
        auto& unused = tx->committed ? tx->active : tx->staged;
        if (!disposeGeneration(unused, nullptr)) m_retainedGenerations.append(unused);
    }
    m_transactions.clear();
    for (auto& record : m_retainedGenerations) {
        if (!disposeGeneration(record, nullptr) && record.loader) {
            // Never unload executable code while plugin-owned work may still run.
            record.loader->setLoadHints(record.loader->loadHints() | QLibrary::PreventUnloadHint);
            record.loader->setParent(nullptr);
        }
    }
    m_retainedGenerations.clear();
}
