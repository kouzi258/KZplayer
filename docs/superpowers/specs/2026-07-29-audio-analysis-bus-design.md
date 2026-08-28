# QtMusic Audio Analysis Bus Design

Date: 2026-07-29

Status: Approved for implementation planning

## 1. Purpose

QtMusic needs music-responsive visuals without allowing visualization work to
affect playback stability. The first vertical slice requires PCM-derived
energy, frequency, and beat data for the immersive playback page while keeping
the existing `PlaybackCoordinator -> VlcPlaybackBackend` audio path unchanged.

The analysis subsystem is optional. Failure, overload, shutdown, or absence of
analysis consumers must never stop, pause, seek, mute, or recreate the primary
player.

## 2. Chosen Approach

Use an independent VLC analysis sidecar.

The primary `VlcPlaybackBackend` remains the only audible player. The sidecar
opens the same resolved playback URL, normally the loopback media-cache URL,
and installs decoded-audio callbacks. It does not produce audible output. Its
PCM callbacks feed a bounded queue consumed by a background analysis worker.

This duplicates decoding only while analysis is needed, but it avoids replacing
the stable audio-output path. Network chunks remain shared through
`MediaCacheGateway`.

Rejected alternatives:

- Replacing VLC audio output with `QAudioSink` would provide exact PCM but
  rewrites the audible device path and increases regression risk.
- Synthetic progress-based animation is cheap but is not music-responsive.

## 3. Architecture

```text
PlaybackCoordinator
  |-- VlcPlaybackBackend ------------> audible VLC output
  |
  `-- AudioAnalysisRuntime
        |-- VlcAnalysisTap ----------> decoded PCM callback
        |-- PcmFrameQueue -----------> bounded SPSC storage
        |-- AudioAnalysisWorker -----> RMS / peak / bands / beat
        `-- AudioAnalysisBus --------> read-only subscribers
                                           |
                                           `-- ImmersivePlaybackPage
```

The coordinator supplies session changes and transport synchronization. It
does not process PCM or expose LibVLC objects.

## 4. Contracts

### 4.1 PCM frame

`PcmFrame` contains:

- media session ID;
- playback timestamp;
- sample rate;
- channel count;
- sample count;
- a fixed maximum sample buffer.

The callback copies no more than the configured maximum number of samples.
Oversized callback blocks are split or truncated according to the queue
contract. The callback performs no allocation, logging, UI work, disk access,
network access, FFT, or blocking wait.

### 4.2 Analysis frame

`AudioAnalysisFrame` contains:

- media session ID;
- playback timestamp in milliseconds;
- RMS;
- peak amplitude;
- eight normalized frequency bands;
- beat strength;
- beat confidence.

All scalar outputs are normalized to the range `0.0..1.0`. Invalid or
non-finite results are replaced with zero.

### 4.3 Diagnostics

`AnalysisDiagnostics` contains:

- produced frame count;
- analyzed frame count;
- delivered frame count;
- dropped frame count;
- queue depth and capacity;
- active consumer count;
- current drift in milliseconds;
- analysis frame rate;
- last classified error.

Diagnostics are read-only and contain no PCM, access tokens, full source URLs,
or private filesystem paths.

## 5. Components

### 5.1 PcmFrameQueue

`PcmFrameQueue` is a fixed-capacity single-producer, single-consumer queue. The
VLC callback is the producer and `AudioAnalysisWorker` is the consumer.

When full, the queue discards the oldest frame and increments `droppedFrames`.
It never waits for the consumer and never grows its backing storage.

### 5.2 VlcAnalysisTap

`VlcAnalysisTap` owns the non-audible VLC media player used for decoded-audio
callbacks. It supports:

- open for a media session and playback URL;
- play, pause, seek, and stop;
- negotiated PCM format publication;
- complete callback removal before player release;
- generation checks that reject callbacks from obsolete sessions.

The sidecar is synchronized from coordinator snapshots. Drift beyond the soft
threshold causes a background seek. Repeated or excessive drift causes sidecar
recreation without changing primary playback.

### 5.3 AudioAnalysisWorker

The worker runs outside the GUI and VLC callback threads. It:

- drains the newest available PCM frames;
- downmixes channels for analysis without modifying playback audio;
- calculates RMS and peak;
- applies a fixed-size window and FFT;
- aggregates FFT bins into eight bands;
- estimates beat strength using a bounded rolling energy history;
- publishes no more than the configured analysis frame rate.

The initial UI rate is capped at 30 frames per second. Overload reduces
analysis delivery frequency before any queue capacity is changed.

### 5.4 AudioAnalysisBus

The bus owns subscriber registration and cancellation. Subscribers receive
immutable `AudioAnalysisFrame` values on their requested Qt thread.

The bus informs `AudioAnalysisRuntime` when the first consumer subscribes and
when the last consumer leaves. Consumer callbacks cannot run on the VLC PCM
callback thread.

### 5.5 AudioAnalysisRuntime

The runtime coordinates the tap, queue, worker, diagnostics, and subscription
state. It starts analysis only when all conditions are true:

- at least one consumer exists;
- a playable media session exists;
- primary playback is playing or buffering;
- analysis is enabled by runtime configuration.

When the final consumer leaves, the runtime keeps the sidecar for a two-second
grace period. A new consumer within that period reuses it. Otherwise the
sidecar stops, callbacks are removed, queues are cleared, and worker activity
becomes idle.

Pause suspends analysis. Stop, media replacement, plugin shutdown, or host
shutdown invalidates the generation and clears queued frames.

### 5.6 PlaybackCoordinator Integration

The coordinator forwards only stable information:

- current media session ID;
- resolved playback URL;
- playback state;
- position changes needed for drift correction;
- seek, pause, resume, stop, and media replacement.

Analysis state is not part of legal playback-state transitions. Analysis
errors never call the coordinator's playback error path.

### 5.7 Immersive Playback Integration

The immersive page subscribes while visible and unsubscribes when hidden.
It consumes analysis frames only on the GUI thread.

Visual mapping:

- RMS drives a restrained record and center-label breathing scale;
- peak adds a short bounded highlight response;
- frequency bands drive an audio-horizon visualization;
- beat strength changes background energy within theme-derived color limits.

Record rotation remains tied to playback state. Cover-derived background
colors and theme tokens remain authoritative. Analysis values modulate
intensity and never replace theme colors.

The page smooths incoming values and returns to a neutral state after pause,
missing data, stale session data, or analysis failure. It performs no FFT.

## 6. Lifecycle

```text
Immersive page visible + primary playback active
  -> subscribe
  -> open or reuse analysis sidecar
  -> produce bounded PCM frames
  -> analyze on worker
  -> deliver at <= 30 FPS

Pause
  -> pause sidecar
  -> drain stale frames
  -> ease UI to neutral

Seek
  -> invalidate queued pre-seek frames
  -> seek sidecar
  -> accept only the current generation

Track change
  -> invalidate old session
  -> remove callbacks and stop old sidecar
  -> clear queue and rolling analysis state
  -> open the new resolved URL

Page hidden
  -> unsubscribe
  -> begin two-second grace period
  -> fully release analysis resources if no consumer returns
```

## 7. Error Handling

Errors are classified as:

- `Unavailable`: sidecar creation or PCM callback setup failed;
- `Desynchronized`: sidecar drift could not be corrected;
- `Overloaded`: analysis repeatedly dropped frames or missed its delivery
  budget.

All classes degrade to a neutral visualization. `Unavailable` disables the
current analysis session. `Desynchronized` first attempts seek correction and
then sidecar recreation. `Overloaded` drops stale work and lowers delivery
frequency.

No analysis error modifies primary volume, mute, output device, position,
queue, or playback status.

## 8. Resource Limits

- Queue storage has a compile-time or validated configuration upper bound.
- PCM callback work is bounded by the maximum copied samples.
- Worker rolling histories have fixed capacities.
- UI delivery is capped at 30 FPS.
- Only one analysis sidecar exists per host playback runtime.
- Analysis is inactive without consumers.
- Sidecar and worker shutdown must remove callbacks before releasing VLC
  objects.

## 9. Verification

White-box verification:

- fixed sine waves map to the expected bands;
- silence produces near-zero RMS, peak, and beat values;
- queue overload drops old frames without blocking the producer;
- timestamps remain monotonic within a session;
- seek and media replacement reject stale generations;
- slow and failing consumers do not block production;
- no-consumer state becomes idle and releases the sidecar after the grace
  period;
- diagnostics counters remain internally consistent.

Integration verification:

- enabling analysis does not change audible volume, speed, device, or output;
- local and HTTP/cache-backed media both produce analysis frames;
- pause, resume, seek, rapid track changes, and immersive-page open/close are
  stable;
- sidecar creation failure leaves primary playback uninterrupted;
- sustained overload keeps memory bounded and primary playback smooth;
- UI updates occur only on the GUI thread;
- host shutdown leaves no analysis thread, timer, callback, VLC player, or
  queued frame alive.

## 10. Out of Scope

- replacing the primary audio output path;
- sample-accurate DJ synchronization;
- production-grade BPM or musical-key detection;
- persistent waveform databases;
- exposing raw PCM to general plugins;
- allowing UI plugins to construct analysis sidecars;
- running analysis continuously while no consumer is visible.

## 11. Acceptance Criteria

The feature is accepted when:

1. the immersive page visibly responds to real PCM energy and frequency data;
2. analysis cannot interrupt or mutate primary playback;
3. memory use remains bounded during overload and long playback;
4. hidden-page and no-consumer states release analysis resources;
5. stale sessions never update the current track's visualization;
6. diagnostics and deterministic DSP tests cover the critical failure paths.
