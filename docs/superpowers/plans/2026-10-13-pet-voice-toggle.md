# Pet Voice Toggle Implementation Plan

> Execute inline using the existing executing-plans workflow. User authorized direct execution without repeated approval.

**Goal:** Control pet speech from the desktop pet with no separate speech UI.

**Architecture:** A headless DeepSeek Voice plugin observes chat and submits host audio jobs only while the desktop pet publishes active/enabled state. Synchronous settings query/configure events handle either start order and reloads.

**Tech Stack:** Qt 6.9.3, MSVC 14.44, existing Qwen3-TTS MCP.

**Spec:** docs/superpowers/specs/2026-10-13-pet-voice-toggle-design.md

## Constraints

- Host continues to own synthesis processes and audio output.
- Preserve existing config keys and unrelated dirty work; no new model or chat client.
- No speech page or navigation entry; one switch in pet settings and right-click menu.

## Task 1: Headless voice service

- [x] Remove widget interfaces, page creation, widget pointers and navigation metadata from plugins/deepseek_voice/deepseekvoiceplugin.{h,cpp,json}.
- [x] Add assistant.voice.configure (enabled/active) and assistant.voice.settings.query events in interface/PluginEvents.h. Configuration changes baseline history and cancel jobs when inactive or disabled. Start queries the running pet synchronously.
- [x] Update tests/plugin_runtime/tst_deepseekvoice.cpp to assert the DLL has no widget interface, observes only while a pet is active, cancels on toggle/stop, and resynchronizes on restart/rollback.

## Task 2: Pet controls

- [x] Add setVoiceEnabled(bool), voiceEnabledChanged(bool) and a checkable menu action in desktoppetwindow.{h,cpp}; keep an open menu in sync.
- [x] Add petVoiceEnabled checkbox and shared setting read/save in desktoppetplugin.{h,cpp}. Publish current state on start, toggle, settings query and stop; stop preserves preference.
- [x] Extend DesktopPetTest with menu/checkbox synchronization, preference persistence, settings-query response and stop cancellation signaling.

## Task 3: Verify and deliver

- [x] Rebuild host, both plugins and affected tests using scripts/build_deepseek_voice.ps1; run voice, pet and assistant regressions plus voice ownership guard.
- [x] Update READMEs and docs/deepseek-voice.md, package the updated host/plugins to a new 20261013 ZIP and verify its extracted ready directory.

Completed 2026-10-13. Seven related Qt suites passed, including real headless DLL + pet integration with both start orders. Headless/ownership guard and full ZIP/extracted-directory verification passed. Evidence: docs/pet-voice-toggle-acceptance.json.
