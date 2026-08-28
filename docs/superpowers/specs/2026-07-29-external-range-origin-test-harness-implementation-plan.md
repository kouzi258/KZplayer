# External Range Origin Test Harness Implementation Plan

Date: 2026-07-29

## Goal

Add deterministic, public-network-free integration coverage for the hybrid
HTTP media cache while keeping Python and all fault-injection code out of
production targets.

## Step 1: Standalone Origin

Create `tests/media_cache/fake_range_origin.py`.

- Use only the Python standard library.
- Bind to loopback and print a JSON ready record.
- Implement HEAD, full GET, and single-range GET.
- Implement control, reset, and counter endpoints.
- Implement delay, throttling, early disconnect, truncation, ignored Range,
  forced status, incorrect reported total, and validator changes.

## Step 2: Qt Process Boundary

Create `tests/media_cache/fakerangeoriginprocess.h/.cpp`.

- Start Python through `QProcess` without a shell.
- Parse the ready record with bounded waits.
- Expose synchronous test-only control and state helpers.
- Guarantee bounded shutdown and stderr capture.

## Step 3: End-to-End Tests

Create `tests/media_cache/tst_mediacacheintegration.cpp`.

- Verify remote fetch followed by memory hit.
- Verify disk hit after gateway restart.
- Verify overlapping request deduplication.
- Verify complete-cache playback after stopping the origin.
- Verify a corrupt disk chunk is rejected and fetched again.
- Verify invalid Range semantics and validator changes are rejected.

All tests use temporary cache roots and deterministic generated payload bytes.

## Step 4: Conditional Build Registration

Modify `CMakeLists.txt`.

- Find Python 3 only under `BUILD_TESTING`.
- Add the integration test only when an interpreter exists.
- Pass interpreter and script paths through test environment variables.
- Leave application and other tests unchanged when Python is absent.

## Static Acceptance

- No production target includes test support files.
- No shell-composed process command exists.
- All waits have explicit timeouts.
- Fault control accepts no filesystem paths or commands.
- The production client has no Python runtime dependency.
