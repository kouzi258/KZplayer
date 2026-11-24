# DeepSeek Voice Implementation Plan

> **For agentic workers:** Use executing-plans to implement this plan task-by-task in the current workspace. User approved the design and requested direct execution; no further design or execution-choice approval is needed.

**Goal:** Provide a reusable local Qwen3-TTS MCP and automatically speak completed DeepSeek pet replies.

**Architecture:** The Python stdio MCP retains the selected model and emits segmented WAV files. The Qt host owns the MCP client and PCM audio output. An unloadable voice plugin observes the existing chat capability and submits voice events.

**Tech Stack:** Python 3.12, mcp 2.3.0, Qwen3-TTS 0.1.1, CUDA PyTorch 2.8.0, Qt 6.9, MSVC 2022.

**Spec:** `docs/superpowers/specs/2026-10-12-deepseek-voice-design.md`

## Global Constraints

- Reuse `E:\Qwen3-TTS-Local` and `cute_v2_lively.pt`; generation stays offline.
- Stdout is MCP JSON-RPC only; inference logs go to stderr.
- Plugins consume chat and EventBus; the host owns process, synthesis scheduling and sound output.
- No additional music player, media cache, database or plugin loader.
- Hot reload must cancel owned requests and remove callbacks before DLL unload.
- Preserve existing uncommitted project changes and the original voice CLI.

### Task 1: Local MCP

**Files:** Create `D:\DeepSeek Voice\voice_runtime.py`, `deepseek_voice_mcp.py`, `deepseek-voice-mcp.ps1`, `mcp-config.example.json`, `tests/test_voice_runtime.py`, `verify_mcp.py`.

**Interfaces:** Tools `get_voice_status()`, `synthesize_speech(text: str, request_id: str = "")`, `release_voice_model()`. Result fields: request_id, text, segments with path/sample_rate/duration_seconds/segment_index, generation_seconds, voice_id.

- [x] Install `mcp==2.3.0` into the existing interpreter and run `python -m pip check`.
- [x] Verify normalization and bounded splitting using `python -m unittest discover -s tests` with code-block-only input, Markdown links, sentence boundaries and a 2000-character limit.
- [x] Implement lazy model loading, a process-wide model lock, serial GPU execution, atomic unique outputs and stderr routing.
- [x] Implement the three typed SDK tools and `server.run(transport="stdio")`.
- [x] Run the official SDK client against the real subprocess, call status, generate two short replies in the same process and verify the second call reports reused model state.

### Task 2: Host voice runtime

**Files:** Create `assistant_voice/voicemcpclient.{h,cpp}`, `voicewav.{h,cpp}`, `assistantvoiceruntime.{h,cpp}`, `tests/assistant_voice/tst_assistantvoice.cpp`, and a deterministic MCP subprocess fixture.

**Interfaces:** EventBus events `assistant.voice.speak`, `.cancel`, `.query`, `.status`; ownerId/requestId on all messages; speak also has text and volume. Status terminal states completed/cancelled/error, with an owner pending count.

- [x] Verify strict WAV PCM parsing and malformed/truncated chunk rejection.
- [x] Implement QProcess MCP initialization/list/call, request matching, progress notifications, bounded stdout, startup/call deadlines and shutdown.
- [x] Implement a bounded owner queue, cancellation and late-result suppression; play host-owned PCM through QAudioSink.
- [x] Use a deterministic subprocess to verify handshake, protocol errors, cancellation, segment ordering and restart after exit.
- [x] Wire creation, host capability publication and destruction into QtMusic; enable the runtime only when Multimedia is available.

### Task 3: Voice plugin

**Files:** Create `plugins/deepseek_voice/deepseekvoiceplugin.{h,cpp,json}`, `tests/plugin_runtime/tst_deepseekvoice.cpp`; modify event/capability definitions and CMake.

**Interfaces:** `IBasePlugin`, `IPluginWidget`, `IPluginWidgetPresentation`, `IPluginLifecycleParticipant`; requires existing chat and host voice capabilities at version 1.

- [x] Build settings with automatic reading, heartbeat option, volume, preview, stop and state; store keys under `DeepSeekVoice/v1/`.
- [x] Baseline existing completed IDs; only new complete replies trigger speak. Skip heartbeat by default, errors and cancellations.
- [x] Verify exactly-once delivery, completion of an already-pending turn, no old-history replay, re-enable baselining and quiesce/rollback cancellation.
- [x] Include the DLL in build copy/install and packaging manifests; ensure it uses the existing plugin host and theme.

### Task 4: Integrated acceptance and handoff

**Files:** Update both READMEs, `app_plugins/README.md`, `docs/deepseek-voice.md` and implementation status in this plan.

- [x] Build the host and plugin with one consistent Qt/MSVC kit in a fresh build tree.
- [x] Run new voice tests, existing assistant/desktop-pet/plugin tests and architecture guards.
- [x] Run actual MCP synthesis and host QAudioSink playback, recording playback completion and generated WAV metadata.
- [x] Document command/configuration, model exclusivity, cancellation, latency, file retention and the built executable/plugin paths.
- [x] Review the diff for unload safety, missing dependencies, output pollution and accidental changes to unrelated user work.

## Result

Implemented and verified on 2026-10-12. Seven affected Qt suites, four Python tests and real CUDA/default-device playback passed. The existing global execution-baseline guard remains failing on the pre-existing SQL DDL locations in library_core/musicplaylistcommands.cpp and music_assistant/chathistorystore.cpp. The voice ownership guard passed. See docs/deepseek-voice.md for runtime paths, acceptance evidence and distribution.
