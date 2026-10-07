# ADR 0015: Bounded audio foundation

- Date: 2026-10-06
- Status: Accepted; native audible verification passed (6 October 2026)
- Owner: FPS Engine project

## Context

M4.5 needs real sound playback on the starter sandbox path while preserving ResourceManager identity,
headless CI, and the established separation between engine APIs and third-party backends. A full
mixer, streaming and advanced spatial effects are explicitly out of scope.

## Decision

- Add one `ResourceKind::Audio` whose immutable `AudioClip` stores decoded signed PCM16 mono frames.
  WAV parsing and the 16 MiB source / 30 second duration bounds are engine-owned.
- Admit miniaudio 0.11.22 at immutable peeled commit
  `350784a9467a79d0fa65802132668e5afbcf3777`, from the official `mackron/miniaudio` upstream, under
  its MIT No Attribution option. Build the C implementation statically and keep all miniaudio types
  inside `engine/audio/miniaudio-backend.cpp`.
- Keep `AudioSystem` engine-owned: 32 bounded voices, generation-checked handles, immutable clip
  snapshots, per-voice/master gain, loop/stop/pause/resume/completion, and one low-level device
  callback. Callback control uses a non-blocking mutex attempt, fixed voice iteration, no file IO,
  no logging, and no release of retained sample buffers.
- Provide deterministic inverse-distance attenuation and equal-power left/right panning in the
  engine's right-handed meter convention (+Y up, -Z forward). Listener/source math is testable without
  the device backend.
- Device initialization failure leaves an initialized but unavailable service and exposes a
  diagnostic; explicit disabled mode supports headless tests. No retry loop is started.
- Author emitter properties in typed GameObjectBlueprint data. Scene entity identity and transforms
  determine runtime source placement; playback handles/cursors never serialize.
- Route `CombatEvents.shots` to one-shot playback only in the sandbox/application and editor layers.

## Consequences and limits

Only uncompressed RIFF/WAVE PCM16 mono is supported, at 8–192 kHz, up to 16 MiB and 30 seconds.
There are no streams, codec plugins, mixer buses, priorities, DSP, HRTF, Doppler, occlusion, reverb,
cones, or voice/network features. Windows x64 MSVC is the verified backend build; upstream documents
macOS/Linux support but this repository's builds do not certify those platforms. Actual audible
verification is a manual acceptance step and is not inferred from compilation or offline tests.

## Verification

`resources.audio`, `gameplay.audio`, `gameplay.game-objects` and `integration.starter-project` cover
bounded decoding, ResourceManager lifecycle, Blueprint persistence/dependency resolution, headless
playback controls, voice reuse, stale handles, spatial math, real starter assets, shot-to-audio request,
emitter start/stop and authored-scene byte preservation. Debug/Release builds and the focused tests
passed as recorded in `docs/agent/status.md`. The project owner reports physical-device listening
acceptance **PASS** (6 October 2026): the rifle shot was audible; the positional loop was audible and
its perceived level changed with distance; pause/resume behaved correctly; and Q stopped the loop.
