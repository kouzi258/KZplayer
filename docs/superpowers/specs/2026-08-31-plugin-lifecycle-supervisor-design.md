# Plugin Lifecycle Supervisor Design

Date: 2026-08-31
Status: Approved for planning
Scope: QtMusic phase 6 plugin-runtime hardening and ABI-readiness validation

## 1. Goal

Harden the existing trusted in-process plugin runtime so dependency resolution, startup,
quiescing, hot upgrade, rollback, and host UI fallback are deterministic and testable.
Validate the design through a real LAN Library plugin upgrade, but do not freeze plugin ABI v1
in this phase.

This work deepens the existing `PluginManager`, `PluginDependencyResolver`, load cache, hot
reload watcher, and Plugin Widget Host. It must not create a second plugin loader, playback
coordinator, media cache, network connection core, or page-hosting system.

## 2. Existing Architecture Assessment

The current runtime already provides:

- plugin discovery and metadata reading;
- manual and automatic loading;
- persistent enable/disable overrides;
- copied DLL loading and file watching;
- basic plugin ID dependency ordering;
- start, stop, unload, and reload entry points;
- plugin page mounting and host fallback pages.

The remaining risks are structural:

- dependencies are plugin ID strings rather than versioned capabilities;
- unresolved cycles are appended to load order instead of being rejected with a full cycle;
- a dependency is treated as available too early instead of requiring a Started provider;
- stop and unload have no asynchronous quiescing contract;
- failed upgrades cannot transactionally restore the previous generation;
- a plugin with unknown live QObject or work can be force-unloaded;
- hot reload failures can retrigger repeatedly for unchanged bad content;
- no real plugin upgrade validates page, capability, and DLL lifetime together.

## 3. Chosen Architecture

Add an internal `PluginLifecycleSupervisor` owned exclusively by `PluginManager`.

Responsibilities remain separated as follows:

- `PluginMetadataReader` reads and validates static metadata.
- `PluginDependencyResolver` resolves capability requirements into a deterministic DAG and
  reports complete cycles.
- `PluginLifecycleSupervisor` owns lifecycle state transitions, quiescing, upgrade staging,
  commit, and rollback.
- `PluginManager` remains the sole public entry for discovery, user activation, hot reload,
  persistent state, and status queries.
- Plugin Widget Host applies only committed lifecycle results and shows host-owned fallback
  pages during update or failure.

The supervisor is not another manager. It receives records and callbacks from `PluginManager`
and returns a structured transaction result. Discovery, watchers, loaders, and user state remain
owned by the existing manager.

## 4. Versioned Capability Dependencies

New metadata declares requirements structurally:

```json
{
  "requires": [
    {
      "capability": "host.media-actions",
      "version": ">=1.0 <2.0",
      "required": true
    }
  ]
}
```

Each provided capability has:

- capability ID;
- semantic version;
- provider plugin ID, or the host provider identity;
- provider generation;
- availability state.

A requirement is satisfied only when a matching provider is in Started state. Loading a DLL or
initializing an instance does not publish its capabilities.

Version parsing uses `QVersionNumber`. The first supported range grammar is intentionally small:

- exact versions such as `1.2.0`;
- lower bounds such as `>=1.0`;
- bounded conjunctions such as `>=1.0 <2.0`;
- wildcard `*`.

The runtime rejects malformed ranges. It does not interpret caret, tilde, disjunction, prerelease,
or package-manager-specific syntax.

The legacy `dependencies` string array remains readable during migration and produces a metadata
warning. A legacy item maps to a required plugin identity dependency only for backward
compatibility; it is not part of the future ABI contract.

## 5. Dependency Graph Rules

The resolver builds edges from consumers to selected Started capability providers. Load planning
also includes discovered providers that can satisfy a requirement after startup.

Rules:

- ordering is deterministic by capability ID and plugin ID;
- required missing capabilities reject the consumer;
- optional missing capabilities do not create graph edges;
- a provider version outside the requested range is reported as incompatible;
- duplicate providers are resolved deterministically and diagnosed;
- cycles reject every plugin in the affected strongly connected component;
- diagnostics report a complete closed path such as `A -> B -> C -> A`;
- startup follows topological order and shutdown follows reverse topological order.

## 6. Lifecycle State Machine

Managed states are:

```text
Discovered -> Loaded -> Initialized -> Starting -> Started
Started -> Quiescing -> Stopping -> Stopped -> Unloading
Staging and RollingBack are upgrade-transaction states.
Any operation may enter Failed with a structured diagnostic.
```

Only the supervisor may perform managed transitions. Repeating an idempotent operation succeeds;
an illegal transition is rejected without invoking plugin code.

Plugin code exceptions or false returns never leave a partially committed state. The supervisor
records the lifecycle phase, plugin generation, error, and rollback result.

## 7. Quiescing Contract

Add an optional `IPluginLifecycleParticipant` interface with these responsibilities:

- `canHotReload()` declares whether a plugin supports in-process upgrade.
- `beginQuiesce(deadline)` stops accepting new UI and business requests.
- `pendingOperationCount()` reports plugin-owned work still in flight.
- `cancelPendingOperations()` requests cancellation at timeout.
- `resumeAfterRollback()` resumes a quiesced old generation after upgrade failure.

Quiescing proceeds as follows:

1. The manager blocks new plugin commands and page creation.
2. Plugin Widget Host replaces the page with an updating fallback.
3. The plugin disconnects observers and cancels or drains plugin-owned requests.
4. The supervisor waits until the pending count reaches zero.
5. At the primary deadline it calls cancellation once and grants a bounded grace period.
6. If work remains, the upgrade aborts and the old DLL stays loaded.

Plugins without this interface remain loadable, startable, stoppable, and manually disableable.
They are not eligible for hot reload. The manager must not claim an unknown QObject graph is safe
to unload.

Host-owned playback, cache, LAN connection, database, and task objects are outside plugin drain
counts. A plugin only drains the observers, network replies, widgets, and private work that it
owns.

## 8. Transactional Upgrade

The load cache retains two immutable generations during an upgrade:

- active generation: the currently committed plugin;
- staged generation: a candidate copied from the changed source DLL.

Upgrade steps:

1. Debounce the source file change and calculate its content digest.
2. Read and validate candidate metadata.
3. Copy the candidate to a new generation path while the active DLL remains untouched.
4. Validate plugin identity, capability versions, requirements, and dependency DAG.
5. Instantiate and initialize the candidate without publishing capabilities or pages.
6. Quiesce the active generation and mount the host updating fallback.
7. Start the candidate.
8. Atomically commit its capability providers and plugin page.
9. Stop, clean up, unload, and remove the old generation.
10. Mark the candidate as the active generation and emit one committed reload event.

Initialization must be private and reversible. Plugins may allocate private QObject state during
initialize, but registration, navigation, commands, and externally visible observers begin only
in start.

## 9. Rollback Semantics

- Failure before active quiescing leaves the active generation unchanged.
- Failure after quiescing but before candidate start unloads the candidate, calls
  `resumeAfterRollback()` on the old generation, and remounts its page.
- Failure after candidate start but before commit stops and cleans up the candidate in reverse
  order, then restores the old generation.
- Failure to restore the old generation keeps the host fallback page and marks the plugin Failed;
  local library and playback continue.
- Failure to unload a candidate retains its generation for diagnostics and does not publish it.
- A failed source digest is suppressed until the source content changes again or the user requests
  an explicit retry.

The transaction result records whether the candidate was rejected, committed, rolled back, or
left in host fallback.

## 10. Plugin Widget Host Integration

The page host receives lifecycle intents rather than observing raw DLL events:

- `prepareForQuiesce(pluginId)` blocks new navigation and shows an updating fallback;
- `commitGeneration(pluginId, widget)` replaces the page after candidate start succeeds;
- `restoreGeneration(pluginId, widget)` restores the old page after rollback;
- `showFailedFallback(pluginId, diagnostic)` leaves a stable host-owned page.

No plugin widget survives its generation unload. Before unloading, the host removes navigation,
disconnects host connections, schedules or performs widget destruction, and verifies the guarded
pointer is null after deferred deletion processing.

## 11. LAN Library Upgrade Validation

LAN Library is the real upgrade sample because it exercises capability lookup, a mounted page,
network activity, catalog synchronization, and host media actions.

Production LAN Library implements the quiescing interface:

- stop accepting page commands;
- detach service observation callbacks;
- cancel or drain plugin-owned page/catalog requests;
- destroy the page before DLL unload;
- retain no ownership of the host LAN connection, playback coordinator, media cache, or database;
- rebind the same host capabilities after rollback or candidate commit.

The test build creates two generations from the production LAN plugin implementation with
different metadata and controlled failure injection. It does not fork a second implementation.

Acceptance scenarios:

- successful `v1 -> v2` upgrade commits one page and one capability consumer;
- a candidate initialization or start failure restores v1;
- an upgrade during catalog synchronization drains or cancels before unload;
- a missing or incompatible host capability rejects v2 while v1 remains active;
- widget and plugin QObject guards are null before old DLL unload completes;
- source watcher failure suppression prevents an infinite reload loop.

## 12. Diagnostics

Plugin status exposes:

- plugin ID, source path, active and staged generation paths;
- source digest and generation number;
- lifecycle state and current phase;
- provided capabilities and versions;
- each requirement, selected provider, and compatibility result;
- complete dependency cycle when present;
- quiesce deadline, pending operation count, and cancellation outcome;
- candidate start/commit error;
- rollback result and current host fallback state.

Diagnostics must not include bearer tokens, passwords, private configuration values, or raw plugin
database contents.

## 13. Testing Strategy

### Unit tests

- version parsing and range matching;
- capability provider selection;
- deterministic DAG ordering;
- complete cycle reporting;
- lifecycle transition table;
- failed-digest suppression.

### Supervisor tests

- successful start and reverse-order stop;
- quiesce completion;
- timeout, single cancellation, and grace-period exhaustion;
- illegal transition rejection;
- candidate initialize, start, commit, cleanup, and unload failures;
- old-generation restoration and host fallback.

### Integration tests

- real LAN Library generation replacement on Windows copied DLL paths;
- active catalog synchronization during upgrade;
- capability disappearance and version mismatch;
- page destruction before unload;
- file watcher debounce and repeated bad-candidate suppression.

The existing plugin, playback, media cache, LAN, and execution-baseline tests remain mandatory.

## 14. ABI Readiness, Not ABI Freeze

This phase produces an ABI-readiness report containing:

- interfaces exercised by the real upgrade;
- fields or virtual methods that still changed during implementation;
- QObject lifetime and ownership findings;
- unsupported legacy metadata;
- successful upgrade and rollback scenarios;
- unresolved platform and black-box risks.

No IID, metadata schema, virtual interface, or host capability structure is declared ABI v1 in
this phase. Freeze may be proposed only after the real plugin upgrade passes, plugin failure leaves
playback and the local library usable, and user black-box validation is complete.

## 15. Explicit Non-Goals

- untrusted third-party DLL sandboxing;
- out-of-process Qt Widget plugins;
- process crash containment;
- automatic marketplace updates;
- parallel activation of two visible plugin generations;
- compatibility with arbitrary package-manager semantic-version syntax;
- plugin ABI v1 freeze.

## 16. Completion Criteria

The phase is complete when:

- capability-version DAG tests pass and cycles are rejected with complete paths;
- only Started providers satisfy dependencies;
- hot reload requires a successful quiesce;
- a failed candidate restores the active generation or a stable host fallback;
- LAN Library succeeds in one real upgrade and one forced rollback scenario;
- no plugin-owned widget or QObject blocks old DLL unload;
- architecture guards still enforce one plugin manager, one page host, one playback coordinator,
  and one media cache;
- Release build and all CTest targets pass;
- the ABI-readiness report explicitly keeps ABI unfrozen.
