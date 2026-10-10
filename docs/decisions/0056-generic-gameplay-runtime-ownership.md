# ADR 0056: Generic gameplay runtime ownership

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Issues: #15 (genre-agnostic gameplay framework)

## Context

The first gameplay implementation placed reusable runtime systems under `gameplay/fps/`. That
made destruction depend on FPS combat event types, placed general sound/VFX and physics pose
write-back beside the rifle, and made generic two-bone pose math part of character presentation.
The engine is intended to use FPS as its first gameplay template, not as the owner of shared engine
services.

## Decision

Move shared runtime ownership into engine modules while preserving the existing runtime behavior:

- `engine/gameplay/` owns gameplay content loading and data-driven destruction.
- `engine/vfx/` owns effect spawn requests and the pooled effect runtime.
- `engine/audio/` owns sound-cue requests and cue playback.
- `engine/physics/` owns write-back of physics body transforms to runtime scenes/entities.
- `engine/animation/` continues to own generic skeletal playback and mesh deformation; that engine
  path already existed and remains the pose source for presentation.
- `engine/animation/` owns reusable rotation-frame/quaternion conversion, frame alignment, rotation
  extraction, and analytic two-bone IK math.
- `gameplay/fps/` retains FPS player/combat/bot behavior, first-person character and weapon
  presentation, weapon feedback, and recoil.

The generic destruction runtime accepts damage through its own entity/amount/type/impact contract;
the FPS `Player` translates hitscan shot records to that contract. Engine gameplay code does not
include or depend on `gameplay/fps/combat.hpp`. Effect/audio/animation code also has no dependency on
FPS presentation code. CMake exposes `fps_gameplay`, `fps_vfx`, and `fps_audio_cues` engine targets;
the existing engine subsystem targets remain static.

This extraction does not change serialized data. `.fpsphysmat`, `.fpsfx`, `.fpscue`,
`.fpsdestruct`, `.fpsobj` v7, and scene v19 retain their existing parsers, ResourceManager identity,
and authored values. No new file format is introduced by this decision.

## Consequences

- Generic content and runtime systems can be reused without including FPS player/combat headers.
- The FPS sandbox and editor Play remain their existing consumers; the FPS-specific presentation and
  weapon runtime stay in `gameplay/fps/`.
- Public C++ locations/namespaces for the moved effect, cue, and body-sync APIs now follow their
  engine modules. Call sites are updated together; serialized content and gameplay tuning are
  unchanged.
- This is only the ownership foundation for issue #15. Pawn/Character, Controller possession,
  GameMode/GameState/PlayerState, camera modes, data-driven movement, new authoring formats/editor
  workflows, script nodes, PlayerStart spawning, and the second playable genre are not implemented
  by this ADR's code change. They require their own tested runtime/editor consumers before being
  described as delivered.

## Verification

Existing destruction, effect/audio cue, pose math, player, editor Play, and starter-project tests
remain the regression gates. Manual FPS sandbox/editor Play verification is still required after
those automated gates pass; no new visual behavior is introduced here.
