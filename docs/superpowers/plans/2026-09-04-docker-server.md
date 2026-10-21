# Docker Server Implementation Plan

**Goal:** Start the existing HTTPS server and MySQL with one command on a Docker host.
**Architecture:** Compose bridge networking; only HTTPS is published. MySQL and the
server identity/catalog use persistent volumes. Music is a separate host directory.
Existing loopback administration remains private and is accessed through docker exec.
**Tech Stack:** Docker Compose v2, Node 22, pnpm lockfile, MySQL 8.4.
**Approved scope:** Server + MySQL; no STM32, client changes, new database layer or
public management API. Execute inline, no subagents, stop at 20 minutes.

## Task 1: Deployment
- [x] Add multi-stage Dockerfile and allowlisted build context; install locked dependencies.
- [x] Add Compose with authenticated database readiness, HTTPS health probe, bounded logs,
      persistent data, read-only music mount and no database/admin published ports.
- [x] Add PowerShell and POSIX launchers: preflight Docker, create random credentials only
      when absent, preserve existing settings, run compose up --build --wait.
- [x] Add container-only admin command using existing loopback routes and CSRF token.

## Task 2: Verification and Handoff
- [x] Add tests for deployment isolation, health probe and real admin route integration.
- [x] Run Node tests, TypeScript checks and deployment regression tests.
- [x] Attempt Docker validation only if Docker exists; report unavailable tooling honestly.
- [x] Document local/remote startup, pairing, persistence, upgrade, stop and backups.
- [x] Inspect diff and commit only completed scoped work; do not push.

## Acceptance
Launchers must fail on missing Docker rather than silently claiming success. No secrets,
host node_modules, certificates, personal music or database files enter the build context.
No destructive reset/down -v command belongs in launchers. Runtime verification on an
actual Docker engine is a separate explicitly reported gate when unavailable locally.

## Implementation Notes
- Added MySqlStore.close and the Fastify shutdown hook so queued writes drain before
  the connection pool ends. Unit coverage uses a controlled pool, not a real MySQL instance.
- The existing tags source directory was accidentally excluded by the global tags ignore
  rule. Restored tracking of the two unchanged source files required by app.ts.
- Launcher tests use stub Docker commands; they verify control flow and secret preservation,
  not container execution. Bash was exercised under Git Bash; PowerShell under Windows PowerShell.
- YAML parsed with PyYAML; shell/PowerShell syntax, TypeScript build and architecture check passed.
- Final server suite: 25 tests passed, including six deployment/shutdown/launcher tests.
- Docker is not installed on this host. Image build, actual MySQL startup, volume permissions
  on Linux/NAS, restart persistence and cross-device playback remain deployment acceptance gates.
