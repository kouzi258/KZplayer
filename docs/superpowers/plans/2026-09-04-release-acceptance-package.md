# Release Acceptance Package Implementation Plan

Approved scope: replace the existing Windows package script, not add a second
deployment system. Execute inline; no subagents; stop after 20 minutes.

## Deliverable

`packaging/package.ps1` consumes a Release build directory and matching Qt tools.
It stages an explicit allowlist (client, six shipped plugins, VLC runtime, MyLog,
Qt dependencies and non-secret documentation), verifies dependencies, then writes
a ZIP, SHA-256 sidecar and per-file manifest with Git/build versions. It refuses
missing inputs and existing output; no personal music, credentials, databases,
cache, debug DLLs or test fixtures are copied. Qt deployment uses the installed
`windeployqt` tool rather than a hand-maintained Qt DLL list.

## Execution

- [x] Replace `packaging/package.ps1`: validate inputs before staging; use unique
  temporary paths; preserve previous artifacts on failure; validate cleanup paths.
- [x] Add `packaging/verify-package.ps1`: verify manifest hashes, file set and
  required runtime files without launching or trusting packaged executable code.
- [x] Replace obsolete packaging instructions with extraction/verification and
  cross-device acceptance cases. Keep installation optional; portable extraction
  is the primary acceptance workflow.
- [x] Add focused script checks for missing inputs, existing output, unexpected
  content and hash corruption; run real Qt/VLC packaging and verify extracted ZIP.
- [x] Smoke-launch only an isolated extracted package with development PATH removed,
  bounded runtime and isolated user data; do not claim real audio/cross-device QA.
- [x] Commit scripts, tests, docs and verification evidence; do not push binaries.

Acceptance commands:

```powershell
./packaging/package.ps1 -BuildDir build -OutputZip dist/QtMusic-acceptance.zip
Expand-Archive dist/QtMusic-acceptance.zip build/package-acceptance
./packaging/verify-package.ps1 -PackageDir build/package-acceptance
```

Release gates remain manual: second Windows machine without Qt, local audio,
trusted LAN pairing/seek, network loss, plugin/theme operations and idle CPU.

## Evidence (2026-09-04)

- Final artifact: `dist/QtMusic-acceptance-20260904-r2.zip`, 103440155 bytes,
  419 manifest entries. SHA-256:
  `08a481265cc0fceb35918c896e7f8bf5f09db8146fda3baa49503ea35566ed2e`.
- Real windeployqt 6.9.0 deployment, x64 PE validation, MSVC app-local runtime,
  required SQLite/Schannel/platform/VLC/business plugin checks passed.
- Six positive/negative package checks passed under PowerShell 7 and 5.1, including
  missing input, unexpected config, corruption, traversal and output preservation.
- The r1 package (same client/runtime binaries, older acceptance text) was launched
  with PATH restricted to Windows system directories and Qt plugin environment
  overrides cleared, using `--portable`. It remained alive for eight seconds,
  created a native window, loaded LAN/playlist/theme plugins and closed normally.
  No existing QtMusic process was interrupted. Final r2 corrects the documented
  launch argument and was independently extracted and manifest-verified.
- Manifest records build-source revision `6dae194` and `sourceDirty=true` because
  packaging/docs changes were not yet committed. It is not a reproducible-build
  attestation, signed release or completed real-device/audio acceptance.
- The prior r1 ZIP is retained, not overwritten. Use r2 for acceptance.
