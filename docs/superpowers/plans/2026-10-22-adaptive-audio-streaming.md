# Adaptive audio streaming implementation plan

> Execution: implement in this authorized session, preserving unrelated working tree changes.

**Goal:** prefer uninterrupted LAN playback by selecting cached AAC streams from measured throughput and sustained buffering.

**Architecture:** extend the existing authenticated representation service, Range cache and playback session lifecycle. The server chooses 48/96/128 kbps with immediate downward adaptation and delayed upward adaptation. The client waits for preparation, measures playback fetches, and reopens a lower rendition at the previous position after sustained buffering. Downloads retain their original source.

**Tech stack:** Fastify/TypeScript, FFmpeg AAC in faststart M4A, Qt 6 C++/VLC.

**Constraints:** preserve manual original/high/data-saver preferences, existing artifact revisions, device authentication and TLS pinning; never silently play the original in automatic mode; ignore stale sessions; bound polling and transcoder execution. No production test files are uploaded.

## Tasks

1. Add `adaptiveStreamingPolicy.ts` and tests for malformed hints, default 96 kbps, weak network 48 kbps, buffering downgrade, and 60-second upgrade hysteresis. Extend representation profiles with `balanced` (128 kbps stereo) and `speech-saver` (48 kbps mono/24 kHz). Preserve high/data-saver encoding revisions.
2. Extend `representationRoutes.ts` with authenticated `POST /media/representations/:mediaId/auto/prepare`, bounded network hints and selected profile metadata. Use existing queue, stable content URLs, ETags and Range delivery. Enable transcoding by default in configuration/deployment; keep explicit disable available. Add bounded FFmpeg process runtime.
3. Extend `LanRepresentationClient` with same-origin authenticated, cancellable preparation polling, a total deadline and request timeout. Include network hints; automatic errors cannot fall back to the original. Extend resolver and tests accordingly.
4. Measure validated playback fetch throughput in `MediaCacheWorker`, forward only active playback sessions through `MediaCacheGateway`, and add conservative adaptation in `PlaybackCoordinator`. Downgrade after 2 seconds of buffering, resume position, and retain pause/stop/seek intent. Add automatic quality selection to LAN UI/defaults; downloading bypasses this policy.
5. Verify server policy/routes and real FFmpeg output/Range delivery. Build the client and LAN plugin; run representation, playback, cache and UI lifecycle regression tests. Document API, settings, deployment and the initial whole-file preparation limitation in `docs/adaptive-audio-streaming.md`.

**Validation commands:** `npm run build`; `node --import tsx --test tests/representation*.test.ts tests/adaptiveStreamingPolicy.test.ts`; `./scripts/build_deepseek_voice.ps1 -Targets @('QtMusic','QtMusicLanRepresentationResolutionTest','QtMusicPlaybackAudioOutputSwitchTest','QtMusicMediaCacheIntegrationTest')`; CTest selected representation/playback/cache targets.

## Completed verification

- Server TypeScript build and 15 selected server tests passed, including real FFmpeg AAC encoding and authenticated Range delivery.
- QtMusic, LAN plugin and targeted test executables built successfully.
- Eight CTest groups passed (LAN UI lifecycle, representation client, remote fetch contract, cache worker, loopback, gateway, offline cache, recovery controller).
- Playback coordinator: 13 checks passed, including asynchronous seek position guarding, sustained buffering downgrade, pause/stop/seek during preparation and manual quality preservation.
- HTTP cache integration: 17 checks passed, including 16 KiB/s adaptive startup/throughput and 16 MiB download resumption.
- No remote deployment or Git upload performed for this change. Existing Qt license-service diagnostics did not prevent successful compilation; no license bypass was configured.
