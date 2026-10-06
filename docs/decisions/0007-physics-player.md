# 0007 — Jolt standing character and fixed-step FPS movement

- **Status:** implemented and automated checks passing; native/manual controller acceptance open
- **Date:** 2026-10-04
- **Owner/approval:** project owner approved proceeding from the confirmed M1 scene to Task 6

## Context and decision

The contract selects Jolt and requires a functioning player/floor/wall/gravity/jump vertical slice.
Integrate reviewed 5.3.0 at immutable commit `0373ec0dd762e4bc2f6acdb08371ee84fa23c6db` using its
library-only Build subdirectory. The MIT/source/platform/maintenance/cost/upgrade review is in LICENSES.
No upstream samples/artwork are copied. SSE2 is the x64 baseline; optional AVX/features are off.

Keep Jolt private to `fps_physics` PImpl with engine-owned settings/state. A CharacterVirtual standing
capsule uses shared immutable arena boxes also consumed by rendering. No custom solver, fake ECS,
premature scene serializer or dynamic-body gameplay is needed. Character feet are the reference point;
eye presentation uses +1.6 m. Default instant planar velocity response applies both in air and on ground.

Use explicit 60 Hz ticks from a core accumulator. Cap catch-up at eight ticks, drop/log excess whole
ticks, preserve fractional interpolation alpha, and keep variable-rate mouse presentation separate.
Jump/reset press commands persist through zero-tick frames, consume once, clear on focus loss and
never retain airborne jump attempts for landing. Runtime version-1 key=value tuning is bounded,
read-only, strictly validated, project-root-contained and rejects unknown future versions.

Project application composition moves to `projects/fps-sandbox/application.cpp`; core does not link
gameplay/physics. The existing application declaration/callers remain compatible. Public Reset action
is appended to preserve previous enum values; no persisted enum/scene data is introduced. Format
checks now cover the new gameplay tree. A platform UTF-8 executable-path service feeds runtime assets.

## Dependency/build review

Reviewed upstream README, LICENSE, Build/CMakeLists and Jolt.cmake before fetching/build execution.
Library-only integration does not run samples or admission-time arbitrary scripts. Parent MSVC runtime
and optimization flags are preserved. CPP_EXCEPTIONS_ENABLED is explicitly on to avoid upstream's
PUBLIC `_HAS_EXCEPTIONS=0` leaking into engine STL/error handling. RTTI is unnecessary in Jolt itself.
Optional profiler/debug-renderer/object-stream/install/IPO are off; engine warning gates remain on.
Keep `Jolt/Jolt.h` in a separate first include group: its macro definitions must precede other headers.

An explicit RAII lease manages the vendor's global factory/types, mutex-protected for overlapping
worlds; last release unregisters/deletes and restores trace. Reject an externally owned factory rather
than silently overwriting it. Local job/temp allocators and body lifecycle belong to each World.

## Alternatives and limits

A rigid-body character is viable later; CharacterVirtual provides controlled swept contact movement
without a dynamic-body impulse policy for this static arena. General dynamic platforms, crouch,
stairs, collision debug drawing and raycast gameplay are deferred. Tuning uses a small versioned text
format to avoid another JSON dependency merely for seven fields; it is not the future scene format.
Fixed ticks reduce render-rate dependence but do not imply cross-platform or network determinism.

Native input automation is blocked by Windows foreground rules. Its gate was not weakened; a failed
temporary same-desktop focus experiment was removed. CPU physics and actual rendered camera checks
pass, but manual native movement/jump/reset/comfort confirmation remains explicitly open.
