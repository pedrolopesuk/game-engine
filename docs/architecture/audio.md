# Audio architecture (M4.5 foundation + R6 mixer first slice)

## Boundaries and dependency

`fps_resources` decodes and caches immutable `AudioClip` values. `fps_audio` owns playback state,
spatial calculations, and a private `AudioBackend` PImpl boundary. The backend's only third-party
types are in `miniaudio-backend.cpp`; no miniaudio API appears in gameplay, scene, renderer or editor
interfaces. SDL3 audio is not used as the engine abstraction.

miniaudio 0.11.22 is pinned to peeled upstream commit
`350784a9467a79d0fa65802132668e5afbcf3777`. Its low-level playback device is statically integrated;
miniaudio decoding, encoding, resource management, graph, high-level engine and generation features
are disabled. See `LICENSES.md` and ADR 0015 for provenance, selected MIT No Attribution license,
redistribution and platform review.

## Audio resources

`ResourceKind::Audio` uses project-scoped IDs such as `audio://audio/rifle-shot.wav`. The runtime
representation owns immutable signed PCM16 mono samples and metadata: sample rate, one channel, frame
count and duration derived from frame count/sample rate. Audio uses the same synchronous stable-ID,
revision, snapshot, diagnostic, unload/reload, dependency and 256 MiB/512-resource manager limits as
other CPU resources. Reload replaces the manager snapshot; active voices retain their prior immutable
snapshot until the voice is recycled.

Accepted sources are ordinary RIFF/WAVE, integer PCM format tag 1, mono, 16-bit, with 8–192 kHz sample
rate. Files are limited to 16 MiB and decoded duration to 30 seconds. Unsupported encodings/channels,
malformed RIFF/chunks, invalid block metadata, excessive duration, unsupported extensions, and paths
outside the project asset root fail with diagnostics. There are no compressed formats or streaming.

## Playback and real-time behavior

`AudioSystem` initializes once, then either owns a device or reports an unavailable/disabled status.
It never retries automatically. It offers `play`, `playOneShot`, loop, stop, pause, resume, completion
state, per-voice gain, bus gains and `stopAll`. The fixed routing topology has Master, SFX and Ambient
buses: SFX/Ambient feed Master; Master gain applies to both routes. The legacy `setMasterGain` API is an
alias for Master bus gain. The 32-voice pool uses `(slot,generation)` handles. At capacity, an incoming
voice steals the lowest-priority eligible Playing voice with priority no greater than its own; ties
resolve by oldest play sequence then slot. Paused voices are protected. If no eligible voice exists,
playback is rejected with a diagnostic.

`renderOffline(span<float>)` synchronously renders caller-owned interleaved stereo float frames at
48 kHz and advances the same voice cursors. It has no device/file/logging dependency and rejects a span
that does not contain whole stereo frames. `update()` continues to advance logical playback only while
the device is unavailable. Both device and offline rendering use the same bounded mixer; summed output
is clamped to `[-1,1]`.

The miniaudio callback receives fixed-format stereo float output. It uses `try_lock`; lock contention
produces silence for that buffer rather than blocking. It traverses at most 32 voices, reads immutable
PCM samples, applies cached gain/pan factors and clamps output. It performs no IO, decoding, logging,
gameplay calls, unbounded allocation, or clip destruction. Main-thread control/recycling retains and
releases snapshots outside callback execution.

No-device initialization failure is non-fatal to gameplay and leaves a diagnostic available to logs
and callers. `--no-render` explicitly disables device acquisition for CI/process tests. Native
audibility remains a separate manual validation.

## Spatial model

The engine convention is right-handed, +Y up, -Z forward, meters. A listener supplies position,
forward and up; point emitters supply position, linear gain, loop policy, bus/priority and typed
attenuation parameters (minimum/maximum distances and rolloff selection). `InverseDistance` remains the
default and retains the prior `minDistance / max(distance,minDistance)` formula; `Linear` stays at unity
through minimum distance and fades to zero at maximum distance. Stereo pan is the clamped source direction dot listener-right; equal-power gains
are `sqrt((1-pan)/2)` and `sqrt((1+pan)/2)`. No HRTF, Doppler, cones, occlusion, obstruction, reverb or
environmental propagation is implemented.

## Authored components and consumers

`AudioEmitterComponent` is a closed typed GameObjectBlueprint component containing a project-relative
WAV reference, gain, loop, distances, SFX/Ambient bus, priority and rolloff. Version-1 `.fpsobj`
records written before the added fields still load: omitted bus/rolloff/priority receive the legacy
behavior defaults (Ambient, InverseDistance, priority 0). New saves write all typed fields without
changing the document version. Blueprint resolution loads the clip through ResourceManager and records
the Blueprint-to-Audio dependency. Play creates runtime handles keyed by stable scene entity IDs; those
handles/cursors are never written to `.fpsobj` or `.fps` files.

The starter arena includes an original `signal-loop.wav` positional emitter at `(5,0,0)` with a 1–18 m
attenuation range. The player fires `rifle-shot.wav` through an application-level mapping from
`CombatEvents.shots` to `playOneShot`; Combat itself has no audio dependency. The editor uses the same
runtime audio controls during Play/Pause/Resume/Stop. Content Drawer validation reports WAV metadata
and ResourceManager failures; the Blueprint Inspector edits the typed emitter properties.

## Deferred and known limits

No streams, MP3/OGG/FLAC, arbitrary submix graphs, DSP, HRTF, Doppler, occlusion, obstruction, reverb,
cones, procedural sound, voice chat, network audio, animation audio events, meters or waveform tools.
Codec/streaming selection and producer/consumer buffer policy are intentionally design-only in ADR
0026. This is a bounded mixer slice, not full R6 completion. Native audible validation must separately
confirm the starter firing sound, positional loop, bus level changes, stop control and distance falloff.
