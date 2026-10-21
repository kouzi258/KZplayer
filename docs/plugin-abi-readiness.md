# Plugin Lifecycle and ABI Readiness

Status: lifecycle acceptance implemented; **ABI v1 is not frozen**.
Evidence date: 2026-09-04. Build used Windows x64, MSVC 2022 and Qt 6.9.0.

## Ownership and publication

- `PluginManager` owns the single private `PluginLifecycleSupervisor`, loader cache,
  capability registry and upgrade transactions. Plugins do not construct a supervisor.
- The host owns playback, LAN credentials/control requests and media caching. The LAN
  plugin consumes `network.lan-connection@2` and `host.media-actions@1`; it does not
  instantiate another player, cache or network manager.
- A candidate is staged from an immutable digest/generation snapshot. Metadata and
  required capabilities are validated before the active generation quiesces.
- Staged capabilities are not resolvable. Publication requires a committed Started
  generation; quiescing deactivates the old provider. Rollback restores it only when
  the old generation can resume. Widget publication uses the generation-aware host.
- `pluginIdForCapability()` also supports discovery/navigation lookup. It is NOT a
  proof that a provider is currently Started. Diagnostics read the registry instead.
- The control page shows declared provisions with publication state and current
  requirement resolution (provider/version/generation). Resolution is a snapshot,
  not an ABI pointer lease or historical binding record.

## Upgrade and cleanup contract

`requestReload()` returning true means accepted/coalesced, not completed. Observe
`reloadFinished` and `PluginInfo`. Commands on a plugin with a pending transaction
are rejected; the management page disables conflicting controls.

Plugins must implement `IPluginLifecycleParticipant` and include it in
`Q_INTERFACES` to support live upgrades. They must close command admission, account
for owned work, cancel cooperatively, and support rollback without duplicating
signal subscriptions. Candidate initialization must not disrupt the active page.

The default quiesce budget is 3000 ms, followed by 1000 ms cancellation grace.
These are event-loop deadlines, not preemption: blocking or malicious plugin code
can still hang or crash the host. Native plugins run with host permissions.

Cleanup verifies pending work and page destruction before calling loader unload.
Failure retains executable code rather than unloading beneath live objects. A
retained generation blocks another upgrade of the same plugin until restart.

Ordinary stop/unload uses the manager's synchronous cleanup path, not an asynchronous
supervisor cold-unload transaction. Busy unload fails and can be retried after drain.
`force` bypasses dependency ordering, not pending-work safety. Shutdown attempts
cleanup and intentionally retains loaders that cannot safely unload until process
exit. This is bounded retention for safety, not a general leak-free guarantee.
The live upgrade must not be advertised as dependent-provider rolling upgrade:
loaded legacy dependents or capability consumers prevent upgrading their provider.

Failed source digests suppress automatic retries for identical content; changed
content or an explicit reload can retry. The displayed suppression digest is the
last rejected content, not a claim that the file currently on disk is identical.
No file hashing, network polling or lifecycle timers are added by the diagnostics UI.

## Metadata support

`provides`: capability ID and stable numeric version. `requires`: capability ID,
version range, and `required` (defaults true). Legacy dependency/capability arrays
remain transitional metadata and may produce warnings. Legacy plugins without
lifecycle participation require an application restart for replacement.

Accepted ranges: `1.2.3`, `>=1.2.3`, `>=1.2.3 <2.0.0`, and `*`.
Unsupported: caret, tilde, OR, prereleases, npm-style wildcards and arbitrary
comparator combinations. Capability versions express contracts, not C++ ABI
compatibility. Missing/incompatible requirements and required dependency cycles
are rejected by the metadata/dependency planner tests.

## Evidence

- Metadata, dependency planner, capability registry and supervisor transition tests.
- Manager DLL fixtures cover init/start failure, successful commit, explicit retry,
  duplicate notifications, pending work and busy ordinary-unload retention/retry.
- Production LAN plugin/page/model sources build five isolated fixture DLLs. They
  cover v1/v2 replacement, failed start, missing/incompatible requirements, retained
  page state, admission gating, deadline cancellation and changed-digest recovery.
- Task 7 passed ten repeated Windows acceptance runs. Task 8 extends these tests to
  verify publication diagnostics, failed digest, live refresh and selection retention.
- Full Qt and Fastify test results are recorded in the implementation plan. Loopback
  integration uses a separate real server process; it does not replace multi-device
  or production-network acceptance.

## Remaining release gates

1. Freeze ownership, allocator, exception and thread rules for every exported C++
   interface. Qt containers, meta-types, queued callbacks, string literals and
   vtables can refer to DLL-owned storage/code after unload if a plugin violates
   the contract. Current guards cannot discover arbitrary external references.
2. Define a supported Qt/compiler/runtime/architecture and build-mode matrix.
   Rebuild host and plugins together today. The LAN service IID changed to `/2.0`;
   mixing prior interface binaries is unsupported.
3. Extend failure acceptance to shutdown during all transaction phases, retained
   generations with arbitrary worker/callback lifetimes, and dependent-provider
   migrations before claiming those workflows are generally supported.
4. Run cross-device/weak-network, long-running idle CPU/memory, actual audio output,
   data-loss and interactive UI acceptance. No result here proves the idle CPU target
   or universal DLL compatibility. Signing/sandboxing and malicious plugin isolation
   are not implemented.

Passing same-source two-generation fixtures is a lifecycle check, not compatibility
between independently compiled third-party plugin releases.
