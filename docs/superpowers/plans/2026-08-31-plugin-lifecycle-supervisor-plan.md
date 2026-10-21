# Plugin Lifecycle Supervisor Implementation Plan

> **Execution rule (user override):** Single-agent execution only. Stop any subtask at 20 minutes, preserve uncommitted work, and wait for user review before continuing. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Harden the existing QtMusic plugin runtime with versioned capability dependencies, deterministic lifecycle transitions, transactional hot upgrade, rollback, and a real LAN Library two-generation acceptance test.

**Architecture:** `PluginManager` remains the only public plugin manager and owner of discovery, loaders, persistence, and watchers. A private `PluginLifecycleSupervisor` coordinates state transitions against manager-owned generation records; `PluginDependencyResolver`, `PluginCapabilityRegistry`, `PluginLoadCache`, and `PluginWidgetHost` remain focused collaborators. The LAN Library plugin supplies the production quiescing implementation used by the upgrade acceptance test.

**Tech Stack:** C++20, Qt 6 Core/Widgets/Test, CMake/CTest, `QPluginLoader`, `QVersionNumber`, Qt signals and timers.

**Spec:** `docs/superpowers/specs/2026-08-31-plugin-lifecycle-supervisor-design.md`

## Global Constraints

- Do not introduce another public plugin manager, plugin loader service, page host, playback coordinator, media cache, or LAN connection core.
- Keep all `QObject`, widget, and `QPluginLoader` destruction on the GUI thread.
- Do not block the GUI thread while waiting for plugin work to drain. Lifecycle transactions advance by queued signals and timers.
- A capability is available only while its provider generation is `Started` and committed.
- Legacy `dependencies` metadata remains readable for compatibility, but it emits a warning and does not make a legacy plugin hot-reloadable.
- Never unload a generation while its lifecycle participant reports pending operations or while a host-owned widget guard still points into that generation.
- Do not freeze plugin ABI v1 in this phase. Produce an ABI-readiness report with explicit open risks.
- Use test-first implementation for every task. Run the narrow test before the task commit, then run the full plugin-runtime suite after Tasks 5 through 8.
- Preserve unrelated working-tree changes. Each task ends in its own commit so the stage can be bisected or reverted.

---

## Task 1: Parse Versioned Capability Metadata

**Files:**
- Create: `plugincapability.h`
- Create: `plugincapability.cpp`
- Modify: `pluginmetadata.h`
- Modify: `pluginmetadatareader.cpp`
- Create: `tests/plugin_runtime/tst_pluginmetadata.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**

```cpp
struct PluginCapabilityRequirement
{
    QString capabilityId;
    QString versionRange;
    bool required = true;
};

struct PluginCapabilityProvision
{
    QString capabilityId;
    QVersionNumber version;
};

class PluginVersionRange
{
public:
    static bool parse(const QString& expression,
                      PluginVersionRange* range,
                      QString* errorString = nullptr);
    bool contains(const QVersionNumber& version) const;
    QString normalizedExpression() const;
};
```

- [ ] Add a failing `QtMusicPluginMetadataTest` covering exact versions, `>=`, bounded conjunctions, `*`, malformed ranges, prerelease rejection, structured `requires`, versioned `provides`, and legacy `dependencies` warnings.

```cpp
void PluginMetadataTest::boundedRangeRejectsUpperMajor()
{
    PluginVersionRange range;
    QString error;
    QVERIFY(PluginVersionRange::parse(">=1.2 <2.0", &range, &error));
    QVERIFY(range.contains(QVersionNumber(1, 9, 4)));
    QVERIFY(!range.contains(QVersionNumber(2, 0, 0)));
}
```

- [ ] Register a reusable `add_qtmusic_plugin_runtime_test()` CMake helper linking `Qt::Core`, `Qt::Test`, and only the source files needed by each runtime test.
- [ ] Implement the restricted grammar from the spec using `QVersionNumber`; reject `^`, `~`, `||`, and prerelease tokens with actionable errors.
- [ ] Extend `PluginMetadata` with `requirements` and `providedCapabilities`. Keep `dependencies` and string `capabilities` populated for compatibility during this phase.
- [ ] Parse JSON objects from `requires` and `provides`. Convert legacy string capabilities to version `0.0.0` and append a migration warning.
- [ ] Make invalid required entries set `metadata.valid = false`; malformed optional requirements are skipped with warnings.
- [ ] Run the narrow test.

```powershell
cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicPluginMetadataTest
ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R QtMusicPluginMetadataTest --output-on-failure
```

- [ ] Commit.

```powershell
git add plugincapability.h plugincapability.cpp pluginmetadata.h pluginmetadatareader.cpp tests/plugin_runtime/tst_pluginmetadata.cpp CMakeLists.txt
git commit -m "feat(plugin): parse versioned capabilities"
```

## Task 2: Build the Capability Registry and Deterministic Dependency Plan

**Files:**
- Create: `plugincapabilityregistry.h`
- Create: `plugincapabilityregistry.cpp`
- Modify: `plugindependencyresolver.h`
- Modify: `plugindependencyresolver.cpp`
- Create: `tests/plugin_runtime/tst_plugindependencyresolver.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**

```cpp
enum class PluginCapabilityAvailability { Staged, Started, Unavailable };

struct PluginCapabilityProvider
{
    QString capabilityId;
    QVersionNumber version;
    QString providerId;
    quint64 generation = 0;
    PluginCapabilityAvailability availability = PluginCapabilityAvailability::Unavailable;
};

struct PluginDependencyDiagnostic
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
    QStringList cycle;
    bool valid = false;
};
```

- [ ] Write failing tests for missing required capability, missing optional capability, incompatible version, deterministic provider selection, staged provider rejection, Started provider acceptance, and complete cycle reporting such as `A -> B -> C -> A`.
- [ ] Implement `PluginCapabilityRegistry` with generation-aware `stage`, `commit`, `deactivate`, and `resolve` operations. Resolution must never return a staged or stopped provider.
- [ ] Replace `sortForLoad()` fallback behavior with `PluginDependencyResolver::buildPlan(...)`. Never append unresolved or cyclic plugins to a nominally valid order.
- [ ] Sort equal candidates deterministically by capability version descending and provider ID ascending; surface ambiguity in diagnostics.
- [ ] Generate `stopOrder` by reversing the valid topological start order.
- [ ] Keep legacy plugin-ID dependency helpers only as a compatibility adapter into synthetic capability requirements; mark the adapter deprecated in comments and diagnostics.
- [ ] Run both runtime tests.

```powershell
cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicPluginMetadataTest QtMusicPluginDependencyResolverTest
ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R "QtMusicPlugin(Metadata|DependencyResolver)Test" --output-on-failure
```

- [ ] Commit.

```powershell
git add plugincapabilityregistry.h plugincapabilityregistry.cpp plugindependencyresolver.h plugindependencyresolver.cpp tests/plugin_runtime/tst_plugindependencyresolver.cpp CMakeLists.txt
git commit -m "feat(plugin): resolve capability dependency graph"
```

## Task 3: Add the Quiescing Contract and Lifecycle State Machine

**Files:**
- Create: `interface/IPluginLifecycleParticipant.h`
- Create: `pluginlifecyclesupervisor.h`
- Create: `pluginlifecyclesupervisor.cpp`
- Create: `tests/plugin_runtime/fakepluginlifecycle.h`
- Create: `tests/plugin_runtime/tst_pluginlifecyclesupervisor.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**

```cpp
class IPluginLifecycleParticipant
{
public:
    virtual ~IPluginLifecycleParticipant() = default;
    virtual bool canHotReload() const = 0;
    virtual bool beginQuiesce(qint64 deadlineMonotonicMs) = 0;
    virtual int pendingOperationCount() const = 0;
    virtual void cancelPendingOperations() = 0;
    virtual bool resumeAfterRollback() = 0;
};

enum class PluginLifecycleState
{
    Discovered, Loaded, Initialized, Starting, Started,
    Staging, Quiescing, Stopping, Stopped, Unloading,
    RollingBack, Failed, Disabled
};

struct PluginLifecyclePolicy
{
    int quiesceTimeoutMs = 3000;
    int cancellationGraceMs = 1000;
    int pollIntervalMs = 25;
};
```

`PluginLifecycleSupervisor` is a queued state machine. It receives generation callbacks from `PluginManager`; it does not own plugin discovery or the loader.

- [ ] Write failing tests using `QSignalSpy` and a fake participant for immediate drain, delayed drain, one-shot cancellation at deadline, cancellation grace expiry, rollback resume, legacy no-hot-reload rejection, and illegal transition rejection.

```cpp
void PluginLifecycleSupervisorTest::doesNotUnloadBusyGeneration()
{
    FakePluginLifecycle plugin;
    plugin.setPendingOperationCount(1);
    supervisor.requestUpgrade(testRequest(&plugin));
    QTRY_COMPARE(plugin.cancelCallCount(), 1);
    QVERIFY(!loaderCallbacks.unloadCalled());
}
```

- [ ] Implement explicit transition validation. Every transition records transaction ID, plugin ID, generation, previous state, next state, and diagnostic text.
- [ ] Drive polling and deadlines with `QElapsedTimer` and single-shot `QTimer`; do not call `QEventLoop::exec()` or sleep on the GUI thread.
- [ ] Call `cancelPendingOperations()` exactly once at the initial deadline. Fail without unloading when the grace period expires and pending count remains nonzero.
- [ ] Reject hot reload when the plugin does not implement `IPluginLifecycleParticipant` or returns `false` from `canHotReload()`.
- [ ] Keep normal cold stop/unload available for legacy plugins after the manager has independently proven no live widget or operation remains.
- [ ] Run the supervisor test and verify it has no timer-dependent flakes across five repetitions.

```powershell
cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicPluginLifecycleSupervisorTest
1..5 | ForEach-Object { ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R QtMusicPluginLifecycleSupervisorTest --output-on-failure }
```

- [ ] Commit.

```powershell
git add interface/IPluginLifecycleParticipant.h pluginlifecyclesupervisor.h pluginlifecyclesupervisor.cpp tests/plugin_runtime/fakepluginlifecycle.h tests/plugin_runtime/tst_pluginlifecyclesupervisor.cpp CMakeLists.txt
git commit -m "feat(plugin): add lifecycle supervisor"
```

## Task 4: Make Plugin Widget Hosting Generation-Aware

**Files:**
- Modify: `pluginwidgethost.h`
- Modify: `pluginwidgethost.cpp`
- Create: `tests/plugin_runtime/tst_pluginwidgethost.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**

```cpp
bool prepareForQuiesce(const QString& pluginId, quint64 generation);
bool commitGeneration(const QString& pluginId,
                      quint64 generation,
                      IPluginWidget* pluginWidget,
                      PluginNavigationPlacement placement);
bool restoreGeneration(const QString& pluginId, quint64 generation);
void showFailedFallback(const QString& pluginId, const QString& diagnostic);
bool hasLiveGenerationObjects(const QString& pluginId, quint64 generation) const;
```

- [ ] Write a Qt Widgets test covering: current page replaced by host-owned updating fallback, staged page invisible before commit, atomic v2 commit, v1 restoration, failure fallback, navigation button preservation, and null `QPointer` guards before unload permission.
- [ ] Change `Entry` to retain committed generation, host-owned fallback page, and guarded plugin page. Do not retain raw plugin widget pointers beyond a transaction boundary.
- [ ] Implement `prepareForQuiesce()` so commands and navigation to the plugin page are blocked while the rest of the shell remains responsive.
- [ ] Implement commit/restore as a single GUI-thread operation. The old page must be removed and destroyed before the supervisor is told it may unload the old DLL.
- [ ] Preserve the navigation entry across successful upgrades; update its title/icon only at commit.
- [ ] Ensure `showFailedFallback()` never calls plugin code and remains usable after the plugin loader is gone.
- [ ] Run the widget-host test with the offscreen platform.

```powershell
cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicPluginWidgetHostTest
$env:QT_QPA_PLATFORM='offscreen'; ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R QtMusicPluginWidgetHostTest --output-on-failure
```

- [ ] Commit.

```powershell
git add pluginwidgethost.h pluginwidgethost.cpp tests/plugin_runtime/tst_pluginwidgethost.cpp CMakeLists.txt
git commit -m "feat(plugin): host transactional widget generations"
```

## Task 5: Integrate Transactional Generations into PluginManager

**Checkpoint 2026-09-04: Task 5.1 and Task 5.2 manager transaction path implemented. Production LAN acceptance is not complete.**

- Implemented immutable cache artifacts keyed by plugin identity, copied-byte SHA-256, and generation. Existing artifacts are verified before reuse; corrupted artifacts are not overwritten.
- Current cold loading now stages an artifact, validates metadata from that exact snapshot, and exposes generation/digest through `PluginInfo`.
- Task 5.2: manager-private active/staged records and one supervisor now implement asynchronous upgrade, capability/page commit, rollback, retired-DLL cleanup, watcher coalescing, and failed-digest suppression. Ordinary `reloadPlugin()` now reports request acceptance; `reloadFinished` reports the outcome.
- Tests use four isolated real DLL fixtures through the public manager API, rather than exposing fake-loader callbacks in production. They cover successful replacement, initialization/start failure, invalid DLL rejection, old instance/page lifetime, pending-work drain, conflicting commands, duplicate notifications, and explicit retry. These are deliberately small runtime fixtures, not a substitute for the production LAN fixtures required by Task 7.
- Verification: Release `QtMusic` and `QtMusicPluginManagerTransactionTest` builds; all seven `QtMusicPlugin|ExecutionBaseline` CTest targets passed. No server/network acceptance or full application black-box test is claimed.
- Conservative boundary: plugins without lifecycle participation require restart. Upgrade of a provider with loaded consumers is rejected; unsafe retired DLLs remain retained. This is not a dependent-plugin rolling upgrade or an ABI freeze.
- Next: Task 6 production LAN quiescing, then Task 7 production two-generation acceptance. Task 8 still owns resolved-capability diagnostics and the complete readiness audit, including cold-unload/shutdown failure behavior.
- Repository path correction: host plugin wiring is currently in `qtmusic.cpp`; the execution-baseline guard is `scripts/check_execution_baseline.cmake` (CTest `QtMusicExecutionBaselineCheck`).

**Files:**
- Modify: `pluginloadcache.h`
- Modify: `pluginloadcache.cpp`
- Modify: `pluginmanager.h`
- Modify: `pluginmanager.cpp`
- Modify: `qtmusic_plugin_runtime.cpp`
- Create: `tests/plugin_runtime/tst_pluginmanagertransaction.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**

```cpp
struct PluginLoadArtifact
{
    QString sourcePath;
    QString cachedPath;
    QByteArray sourceDigest;
    quint64 generation = 0;
};

PluginLoadArtifact stage(const QString& sourcePath,
                         const QString& pluginId,
                         quint64 generation,
                         QString* errorString = nullptr) const;

bool requestReload(const QString& pluginId, QString* errorString = nullptr);
```

- [ ] Write a manager transaction test with fake loader callbacks for v1 active plus v2 staged. Cover candidate metadata rejection, candidate initialization failure, candidate start failure, successful commit, old-generation resume, stable host fallback, and unchanged failed-digest suppression.
- [ ] Make cache paths immutable per plugin ID, source digest, and generation. Retain both active and staged artifacts until commit or rollback finishes.
- [ ] Replace the single `PluginRecord` loader/plugin fields with manager-private active and staged generation records. Keep `PluginInfo` source-compatible while adding lifecycle state, active generation, source digest, rollback diagnostic, and resolved capabilities.
- [ ] Instantiate one `PluginLifecycleSupervisor` inside `PluginManager`. Feed it manager-owned callbacks for stage, initialize, start, stop, unload, widget prepare/commit/restore, and capability registry commit/deactivate.
- [ ] Change hot-watcher reload to enqueue `requestReload()`. Coalesce duplicate events while a transaction is active.
- [ ] Validate the candidate and initialize it privately before quiescing v1. Do not publish staged capabilities or pages.
- [ ] Commit in this order: start candidate, commit capability registry, commit widget generation, mark candidate active, then destroy and unload the old generation.
- [ ] Roll back in reverse order. If v1 cannot resume, show the host-owned failure page and leave no stale capability provider registered.
- [ ] Store failed source digests per plugin ID. Ignore watcher retries for the same digest until file content changes or the user explicitly requests retry.
- [ ] Adapt existing synchronous `reloadPlugin()` to mean “transaction accepted”; final success or rollback is reported by new transaction signals and `PluginInfo` diagnostics.
- [ ] Run all plugin-runtime tests and the execution-baseline guard.

```powershell
cmake --build build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release --target QtMusicPluginManagerTransactionTest QtMusic
ctest --test-dir build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release -R "QtMusicPlugin|ExecutionBaseline" --output-on-failure
```

- [ ] Commit.

```powershell
git add pluginloadcache.h pluginloadcache.cpp pluginmanager.h pluginmanager.cpp qtmusic_plugin_runtime.cpp tests/plugin_runtime/tst_pluginmanagertransaction.cpp CMakeLists.txt
git commit -m "feat(plugin): transact plugin generations"
```

## Task 6: Make LAN Library Safely Quiesce

**Checkpoint 2026-09-04: production lifecycle implementation.**

- The existing host service is `lan_connection/lanlibraryruntime.{h,cpp}`, not the proposed `lanlibraryservice` files. It reuses `LanConnectionService` and `LanCatalogClient`; no new network manager or playback/cache owner was introduced.
- Admission suspensions are keyed by the plugin `QObject` owner. Removing or destroying an old owner cannot remove a candidate's suspension. Staging a candidate creates a disabled page without pausing the active generation.
- Control/catalog replies drain normally, or are aborted on supervisor cancellation. Cancelled connection checks restore their preceding state instead of invalidating trusted playback context. Passive discovery and already submitted host media playback/download tasks remain host-owned, outside this cancellation scope.
- Pages disconnect their snapshot subscription during quiesce, reject queued commands, and reconnect once on resume. Cleanup destroys the page before releasing its admission suspension.
- `ILanLibraryService` and `ILanConnectionService` use IID `/2.0` after the vtable extension. Rebuild host and dependent plugins together; this is not a stable ABI declaration. LAN metadata keeps its legacy capability array temporarily and additionally declares `music.lan-source@1`, `network.lan-connection@2`, and `host.media-actions@1` contracts.
- Host capability publication and dependency ordering now use the existing capability registry, so the new required host capabilities do not silently prevent LAN auto-loading.
- Task 7 remains separate: production DLL v1/v2 replacement, forced failed-start rollback, and repeated upgrade acceptance have not been claimed by these direct production-class lifecycle tests.

**Files:**
- Modify: `plugins/lan_library/lanlibraryplugin.h`
- Modify: `plugins/lan_library/lanlibraryplugin.cpp`
- Modify: `plugins/lan_library/lanlibraryplugin.json`
- Modify: `plugins/lan_library/lanlibrarypage.h`
- Modify: `plugins/lan_library/lanlibrarypage.cpp`
- Modify: `interface/ILanLibraryService.h`
- Modify: `lan_connection/lanlibraryruntime.h`
- Modify: `lan_connection/lanlibraryruntime.cpp`
- Create: `tests/plugin_runtime/tst_lanlibrarylifecycle.cpp`
- Modify: `CMakeLists.txt`

- [x] Write a failing lifecycle test against production LAN classes covering command admission before quiesce, command rejection during quiesce, in-flight request count, cancellation, drained completion, and rollback resume.
- [x] Implement `IPluginLifecycleParticipant` on `LanLibraryPlugin` and add it to `Q_INTERFACES`.
- [x] Add bounded operation tracking to `ILanLibraryService`/`LanLibraryRuntime`: `pendingOperationCount()`, `cancelPendingOperations()`, and an owner-scoped admission gate. Reuse the existing LAN connection/catalog clients; do not add another network manager.
- [x] Make `LanLibraryPage` disable browse, refresh, download, favorite-sync, and playback-source requests during quiesce while retaining visible state for rollback.
- [x] Have `resumeAfterRollback()` reopen command admission and reconnect only the existing service signals; prevent duplicate connections with unique/scoped connections.
- [x] Migrate LAN metadata to versioned `provides` and `requires`, including its host media and LAN service capabilities. Keep legacy arrays for one compatibility release with warnings documented.
- [x] Verify the page guard is null after cleanup and tracked control/catalog operations are zero after cancellation; already delegated host media work is not plugin-owned.
- [x] Build Release host, LAN plugin, lifecycle and affected test targets; all 16 `QtMusic(Lan|Plugin|PinnedRequest)|ExecutionBaseline` CTest targets passed, including the independent server process integration test (31.93 seconds).

```powershell
cmake --build build --config Release --target QtMusicLanLibraryLifecycleTest QtMusicLanLibraryPlugin
ctest --test-dir build -C Release -R "QtMusic(Lan|Plugin|PinnedRequest)|ExecutionBaseline" --output-on-failure
```

- [ ] Commit.

```powershell
git add plugins/lan_library interface/ILanLibraryService.h interface/ILanConnectionService.h interface/PluginCapabilities.h lan_connection pluginmanager.cpp tests/plugin_runtime/tst_lanlibrarylifecycle.cpp tests/lan_connection/tst_lancatalogclient.cpp CMakeLists.txt README.md docs/superpowers/plans/2026-08-31-plugin-lifecycle-supervisor-plan.md
git commit -m "feat(lan): support plugin quiescing"
```

## Task 7: Validate Real LAN Plugin DLL Upgrades

**Checkpoint 2026-09-04: implementation and acceptance.**

- Five isolated DLL targets share the production plugin/page/model source list. Metadata distinguishes fixture generations; the production `version()` implementation is not forked. Failed start is a compile-time fixture flag, not a runtime setting.
- The test uses the public manager/widget host and real `LanLibraryRuntime`. `LanTestHost` only bridges the host capability and counts media commands; it is shared with the existing direct lifecycle test.
- Actual atomic file replacements trigger the watcher. Assertions cover generation/digest changes, old page/root destruction, retained search state after rollback, command admission, rejected dependencies before quiesce, and duplicate-digest suppression followed by recovery with changed content.
- A loopback TCP peer deliberately stalls TLS for the real connection service. The two pending-operation cases exercise normal terminal completion and supervisor deadline cancellation. This is not an Internet/TLS success test or an audio playback black-box test.
- The failed-start case was observed failing before the fixture hooks were implemented. Release host and affected test targets build successfully. Acceptance passed ten consecutive runs (144.76 seconds); the other 16 plugin/LAN/pinned-request/baseline CTests passed (26.24 seconds), including the independent server process integration test. JSON parsing and `git diff --check` passed. Qt tools emitted existing license-service diagnostics, but the build returned success; no license bypass was used.

**Files:**
- Modify: `plugins/lan_library/lanlibraryplugin.h`
- Modify: `plugins/lan_library/lanlibraryplugin.cpp`
- Create: `tests/plugin_runtime/fixtures/lanlibraryplugin-v1.json`
- Create: `tests/plugin_runtime/fixtures/lanlibraryplugin-v2.json`
- Create: `tests/plugin_runtime/fixtures/lanlibraryplugin-v2-incompatible.json`
- Create: `tests/plugin_runtime/tst_lanpluginupgrade.cpp`
- Modify: `CMakeLists.txt`

- [x] Parameterize only the metadata file and test failure injection through compile definitions. All fixture DLLs must build the same production `lanlibraryplugin.cpp`, page, and model sources.

```cpp
#ifndef QTMUSIC_LAN_PLUGIN_METADATA_FILE
#define QTMUSIC_LAN_PLUGIN_METADATA_FILE "lanlibraryplugin.json"
#endif

Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE QTMUSIC_LAN_PLUGIN_METADATA_FILE)
```

- [x] Add private test-only shared-library targets `QtMusicLanLibraryPluginV1`, `QtMusicLanLibraryPluginV2`, `QtMusicLanLibraryPluginV2FailStart`, `QtMusicLanLibraryPluginV2Incompatible`, and `QtMusicLanLibraryPluginV2Missing`. Put them in an isolated fixture output directory, not `app_plugins`.
- [x] Pass fixture DLL paths to `QtMusicLanPluginUpgradeTest` using target-file generator expressions. Never locate fixtures by guessing filenames.
- [x] Add an acceptance test for v1 load/start, v2 file replacement event, candidate stage, v1 quiesce, v2 commit, and old widget/plugin-root destruction through the manager unload path.
- [x] Add forced v2 start failure and assert v1 resumes with the same active generation, capability lookup, and page restored. Registry binding diagnostics remain Task 8 work.
- [x] Add a pending LAN operation case and assert old widget/plugin-root destruction occurs only after completion or bounded cancellation.
- [x] Add incompatible requirement and missing capability cases; v2 must be rejected before v1 quiesces.
- [x] Add repeated bad-file notifications and assert a single transaction for one failed digest, followed by a new transaction after digest change.
- [x] Run the integration test repeatedly to expose Windows DLL lifetime and watcher timing failures.

```powershell
cmake --build build --config Release --target QtMusicLanPluginUpgradeTest QtMusicLanLibraryLifecycleTest QtMusicPluginManagerTransactionTest QtMusic
ctest --test-dir build -C Release -R '^QtMusicLanPluginUpgradeTest$' --repeat until-fail:10 --output-on-failure
ctest --test-dir build -C Release -R 'QtMusic(Lan|Plugin|PinnedRequest)|ExecutionBaseline' --output-on-failure
```

- [x] Commit implementation and acceptance evidence with `test(plugin): validate LAN plugin upgrades`.

```powershell
git add plugins/lan_library/lanlibraryplugin.h plugins/lan_library/lanlibraryplugin.cpp tests/plugin_runtime/fixtures/lanlibraryplugin-*.json tests/plugin_runtime/tst_lanpluginupgrade.cpp tests/plugin_runtime/lan_test_host.h tests/plugin_runtime/tst_lanlibrarylifecycle.cpp CMakeLists.txt README.md docs/superpowers/plans/2026-08-31-plugin-lifecycle-supervisor-plan.md
git commit -m "test(plugin): validate LAN plugin upgrades"
```

## Task 8: Expose Diagnostics and Record ABI Readiness

**Checkpoint 2026-09-04: diagnostics and readiness implementation.**

- Extended the existing manager snapshot/admin model/control page, without another manager or page. The read-only details show current registry resolution, publication state, generation, transaction state, source/failed digests and rollback reason. Refresh preserves selection and gates conflicting actions; automatic upgrade failures no longer open repeated modal warnings.
- Transition logs identify plugin, transaction, generation, role and named states. Loader diagnostics substitute generation identity for internal cached DLL paths.
- The architecture guard is `scripts/check_execution_baseline.cmake`, not the originally proposed Python file. It first failed on missing diagnostics, then passed after implementation; it checks supervisor ownership, plugin isolation and shared production LAN fixture sources.
- Added busy ordinary-unload retention/retry acceptance and extended production LAN tests with live admin-page selection and diagnostic assertions. Windows native rendering was inspected at 1100x720 logical pixels. Offscreen rendering lacks installed fonts in this Qt environment, so it is used for behavior assertions rather than typography acceptance.
- Full Release build and all 43 Qt CTest targets passed (59.35 seconds), as did all 19 Fastify tests. All 31 source JSON/UI/QRC files parsed successfully. Existing Qt license-service and missing optional Qt WebSockets/Vulkan notices remain environment limitations, not silently bypassed checks.
- Readiness explicitly leaves ABI unfrozen. Ordinary unload/shutdown remains synchronous and retains unsafe loaders. Arbitrary worker/callback shutdown matrices, dependency rolling upgrades, cross-device/performance/data-loss and real audio black-box acceptance remain release gates, not completed claims.

**Files:**
- Modify: `plugincontrolpage.h`
- Modify: `plugincontrolpage.cpp`
- Modify: `docs/execution-baseline.md`
- Create: `docs/plugin-abi-readiness.md`
- Modify: `scripts/check_execution_baseline.cmake`
- Modify: `pluginmanager.h`, `pluginmanager.cpp`, `pluginmanager_transaction.cpp`
- Modify: `pluginadminmodel.h`, `pluginadminmodel.cpp`
- Modify: `tests/plugin_runtime/tst_lanpluginupgrade.cpp`, `tests/plugin_runtime/tst_pluginmanagertransaction.cpp`, `CMakeLists.txt`
- Modify: `README.md`

- [x] Add a failing architecture-guard assertion that `PluginManager` is the only owner of `PluginLifecycleSupervisor`, plugins do not instantiate it, and LAN plugin fixtures compile production sources rather than a fork.
- [x] Show active generation, lifecycle state, provided/resolved capabilities, pending transaction, last rollback reason, and failed-digest suppression in the existing plugin control page. Do not add another management page.
- [x] Make transaction diagnostics readable in logs without exposing cached DLL paths as user-facing identity.
- [x] Update the execution baseline with the implemented lifecycle guarantees and the explicit rule that capability publication requires a committed Started generation.
- [x] Write `docs/plugin-abi-readiness.md` with proven invariants, remaining binary compatibility hazards, legacy plugin behavior, unsupported version-range syntax, and the evidence required before a future ABI v1 freeze.
- [x] Update README deployment/plugin-author guidance with structured `requires`/`provides`, quiescing obligations, and upgrade rollback behavior.
- [x] Run JSON/XML/static architecture checks, configure, build, all CTests, and server tests.

```powershell
cmake -DQTMUSIC_SOURCE_DIR=. -P scripts/check_execution_baseline.cmake
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure --timeout 90
npm --prefix QtMusicServerFastify test
```

- [x] Inspect the final diff for accidental ABI freeze language, duplicate managers, test fixture artifacts in `app_plugins`, generated build files, or unrelated edits.

```powershell
git status --short
git diff --check
git diff --stat HEAD~7..HEAD
rg -n "ABI.*frozen|stable ABI|PluginLifecycleSupervisor" docs plugin* plugins interface tests
```

- [x] Commit the diagnostics and readiness documentation after final regression.

```powershell
git add plugincontrolpage.h plugincontrolpage.cpp pluginadminmodel.h pluginadminmodel.cpp pluginmanager.h pluginmanager.cpp pluginmanager_transaction.cpp docs/execution-baseline.md docs/plugin-abi-readiness.md scripts/check_execution_baseline.cmake README.md CMakeLists.txt tests/plugin_runtime/tst_lanpluginupgrade.cpp tests/plugin_runtime/tst_pluginmanagertransaction.cpp docs/superpowers/plans/2026-08-31-plugin-lifecycle-supervisor-plan.md
git commit -m "feat(plugin): expose lifecycle diagnostics and readiness"
```

## Final Acceptance

- [x] `PluginManager` remains the sole public manager and the sole supervisor owner.
- [x] Missing, incompatible, or cyclic required capabilities reject activation with deterministic diagnostics.
- [x] Staged generations publish neither capabilities nor pages.
- [x] LAN v1 to v2 succeeds without restarting the host.
- [x] Production LAN start failure restores v1; initialization failure is covered by the generic DLL fixture.
- [x] Busy LAN generations drain or cancel before unload; timeout never forces unload.
- [x] Plugin pages are destroyed before loader unload; tracked plugin roots are destroyed by successful unload. Arbitrary external references remain a plugin contract obligation.
- [x] An unchanged failed source digest does not cause a reload loop.
- [x] All Qt tests, architecture guards, and server tests pass.
- [x] ABI readiness is documented without declaring ABI v1 frozen.
