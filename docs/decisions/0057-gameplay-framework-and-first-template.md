# ADR 0057: Generic gameplay framework and FPS first template

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Issue: #15 (genre-agnostic gameplay framework)
- Supersedes: the remaining deferred-work boundary in ADR 0056; ADR 0056's ownership extraction remains valid

## Context

ADR 0056 moved shared content, effects, audio cues, body synchronization and pose math out of the
FPS folder, but runtime Play still constructed one hard-coded FPS player. A second genre needs to
reuse the same world, physics, ResourceManager and authored component model without inheriting FPS
combat or first-person camera assumptions.

## Decision

- `engine/gameplay/` owns validated movement tuning, movement command generation, Pawn/Character
  composition data, Controller possession, GameMode spawning/respawn policy, GameState/PlayerState,
  script-native bindings and the shared Camera Manager. Physics continues to own collision solving;
  gameplay-facing APIs use engine value types only.
- A Pawn is an `.fpsobj` with typed Character, Camera and Movement components. A Character uses the
  same composition and the configured engine CharacterVirtual capsule. A Controller possesses a
  stable Scene entity id. GameMode resolves the default Pawn Blueprint through ResourceManager and
  spawns it at the lowest-id PlayerStart, falling back to the historical `(0, 0, 3)` spawn when a
  level has no marker.
- `.fpsgamemode` selects the Pawn, Player/AI Controller class, HUD Widget, Camera Mode and validated
  respawn policy. `.fpsmove` owns walk/sprint speed, acceleration/deceleration, jump/gravity, air
  control, step/slope limits, fly speed and swim speed. The runtime handles Walk, Fall, Fly and Swim;
  the first FPS data asset sets acceleration/deceleration to zero and reproduces the prior direct
  planar velocity behavior.
- Camera Manager supports first-person, third-person spring arm with physics sweep, top-down and
  orbit views. The existing FPS first-person presentation remains in `gameplay/fps/`; third-person
  uses the same mannequin skeletal asset with no weapon or combat input.
- Visual-script native functions are registered through an engine-owned context for Possess,
  Unpossess, Get Player Pawn/Controller, Spawn Actor, Set View Target, Set Camera Mode, Respawn,
  Get Score and Set Score. They operate on the active runtime Scene/Controller/GameState and do not
  depend on editor code.
- World Settings owns an optional `.fpsgamemode` override; `project.fpssettings` owns the default
  GameMode. The editor creates/opens GameMode and movement assets from the Content Drawer, exposes
  World Settings selection, authors Pawn components in the existing schema-driven Blueprint editor,
  and creates a selectable PlayerStart actor with a viewport icon.
- FPS is the starter template (`fps.fpsgamemode`, FPS Pawn Blueprint, `.fpsmove` tuning and its
  data-driven WeaponComponent). The Third Person test level overrides that mode and uses the same
  mannequin and shared movement/physics runtime.

## Serialization and migration

- `.fpsgamemode` is `fps-game-mode 1`; `.fpsmove` is `fps-movement 1`. Both are UTF-8 text, use the
  shared schema field reader/writer, reject unknown/duplicate fields and invalid ranges, and have
  round-trip and rejection coverage.
- `.fpsobj` v8 registers CharacterComponent, CameraComponent and MovementComponent. Versions 1–7
  migrate in memory without changing their authored component values.
- Scene v20 adds `world-game-mode "<path>"` and one `player-start 0|1` record per entity. Scene v1–19
  migrate in memory; older entity records receive `player-start 0` and an empty World Settings mode
  override.
- `project.fpssettings` v2 adds `default-game-mode`; v1 migrates in memory with an empty value so
  projects without a GameMode continue using their prior runtime behavior.

## Consequences

- FPS movement is now a data-configured consumer of shared movement logic, while weapon behavior,
  recoil and first-person presentation remain FPS-specific.
- Existing legacy projects preserve their prior default scene spawn and movement behavior. New
  projects can use PlayerStart and GameMode assets without hard-coded asset names in runtime code.
- The closed, typed component model remains small; this does not introduce arbitrary user-defined
  reflection, inheritance graphs, networking or a general ECS rewrite.
- Acceleration is optional and zero means direct velocity control. Character step height defaults to
  zero to preserve the old player's stair-up behavior; floor stick-down and the 45-degree default
  slope remain in the physics CharacterVirtual policy.
- Third-person has a complete spawn/possess/move/camera path, but no weapon, combat HUD, animation
  authoring workflow, network replication or AI behavior beyond the existing AIController ownership
  interface.

## Verification

- Automated tests cover new text assets and rejection paths, `.fpsobj` v7 migration, Scene v19
  migration/round-trip, Project Settings v1 migration, PlayerStart/GameMode spawning, possession,
  respawn delay/limit, script-native operations, both genre modes and per-fixed-tick legacy FPS
  movement trajectory equivalence.
- Debug, Release and Release `--gpu-tests` are required for acceptance. GPU tests do not replace
  manual visual/play verification.
- **Pending human verification:** launch the starter FPS and the editor, open
  `scenes/third-person-test.fps`, Play, inspect spring-arm collision, walk/jump, and verify Stop
  preserves the authored level. Review ADR 0057 and the `.fpsobj`/Scene migration policy.
