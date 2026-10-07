# ADR 0026: Audio mixer first vertical slice

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: R6 issue #38, Audio mixer, streaming & compressed formats

## Context

The M4.5 audio service has 32 bounded mono-PCM voices, one master gain, inverse-distance attenuation,
and a non-blocking device callback. Issue #38 calls for mixer routing, attenuation/concurrency,
streaming and compressed formats. This implementation slice is deliberately limited to buses,
deterministic voice stealing, selectable attenuation, and deterministic device-free output rendering.
It must preserve existing `.fpsobj` assets and remain safe when no audio device is available.

## Decision

- Keep the engine-owned `AudioSystem` as the mixer. Implement fixed built-in Master, SFX, and Ambient
  buses, each with a validated gain in `[0,4]`. SFX and Ambient sum into Master; a voice may route
  directly to Master or to one of the two source buses. The master gain API remains a compatibility
  alias for the Master bus gain.
- Give `PlaybackOptions` an explicit bus and integer priority. When all slots are active, steal the
  lowest-priority playing voice whose priority is no greater than the incoming voice; break ties by
  oldest play sequence and then slot index. Paused voices are protected. If no eligible voice exists,
  reject playback with a diagnostic. Generation-checked handles continue to invalidate stolen voices.
- Add engine-owned attenuation settings with the current inverse-distance curve as the default and a
  linear-to-silence alternative. Existing minimum/maximum defaults and inverse-distance behavior stay
  identical. Blueprint additions remain backward-readable with defaults for legacy version-1
  `.fpsobj` audio-emitter records; no `.fps`, `.fpsobj`, `.fpsmesh`, or `.fpsproj` version changes.
- Extract the bounded mixer into one engine routine used by the device callback and a synchronous
  offline-render API. Offline output is interleaved stereo float at 48 kHz, advances the same voice
  cursors, and clamps final samples to `[-1,1]`. It performs no device access, file IO or logging.
- Preserve the existing callback's try-lock behavior and bounded traversal. The callback remains
  non-blocking on control-lock contention, does no file IO/logging, and keeps miniaudio types private
  to `miniaudio-backend.cpp`.
- Record streaming and compressed-format architecture only here: future streaming must own bounded
  decode buffers and a producer/consumer handoff; codec choice, licenses, resource representation,
  seeking and failure policy require a separate reviewed ADR and implementation issue. No codec or
  streaming implementation is included in this slice.

## Alternatives considered

- Add a general user-authored mixer graph now: deferred because there is no audio editor/graph authoring
  workflow and the issue asks for a first vertical slice, not an unconsumed graph framework.
- Keep rejecting when the voice pool is full: avoids voice management but does not satisfy the requested
  concurrency/priority policy.
- Add a third-party mixer/codec dependency: unnecessary for the current PCM mixer and would introduce
  license/build review without satisfying this slice's bounded scope.

## Consequences and remaining work

The mixer has exactly three built-in buses and no arbitrary submix topology or effects. Voice stealing is
deterministic but may cut an equal-priority older sound. Attenuation is a small typed setting, not a
separate ResourceManager asset. Offline rendering is synchronous and shares the live voice state; callers
must treat it as an explicit render operation. Streaming, Ogg/Opus/other compressed formats, resampling
quality improvements, effects, meters, editor mixer/attenuation tools, occlusion and HRTF remain future
work. Review the bus topology, equal-priority steal behavior, component compatibility policy, and offline
render contract before accepting this ADR.

## Verification plan

Focused tests will render known PCM clips without a device and check bus gains/routing, attenuation curve
selection and invalid settings, deterministic stealing/stale handles, output bounds/no clipping, and
legacy Blueprint loading. Full Debug/Release CTest and formatting/diff checks are required. Physical
audible verification remains pending human work.
