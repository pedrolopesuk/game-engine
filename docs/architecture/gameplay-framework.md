# Gameplay framework

**Status:** issue #15 foundation extraction. The shared-runtime ownership below is implemented;
the Pawn/Controller/GameMode runtime and second genre described in the roadmap are not yet present.
See ADR 0056. FPS remains the first consumer and its current startup/Play path is unchanged.

## Current shared-runtime boundary

| Responsibility | Engine owner | FPS-specific consumer |
|---|---|---|
| Physical Material, Effect, Sound Cue, Destruction Preset and project gameplay-content loading | `engine/gameplay/` | `gameplay/fps/Player` and `WeaponFeedback` |
| Destruction health/stages, fractures, cells, collapse and explosive runtime | `engine/gameplay/` | FPS hitscan translates hit records to generic damage calls |
| Effect requests, pooled particles/tracers/decals/lights and delayed sounds | `engine/vfx/` | FPS weapon feedback and generic destruction |
| Sound Cue resolution and playback requests | `engine/audio/` | FPS weapons/destruction and sandbox/editor Play hosts |
| Physics body pose synchronization | `engine/physics/` | Sandbox/editor Play apply simulation poses to runtime scenes |
| Skeletal playback and mesh deformation | `engine/animation/` | FPS character presentation consumes engine poses |
| Rotation-frame/quaternion math, frame alignment and two-bone IK | `engine/animation/` | First-person character/weapon presentation |

Authored gameplay data continues to use ResourceManager-backed, versioned text assets. These moves
do not alter scene or `.fpsobj` serialization. Renderer, physics-library, platform, and editor types
remain behind their existing engine interfaces.

## Adding a genre (target workflow)

The workflow below is the intended issue #15 architecture, not a claim that those classes already
exist. The implementation must provide each step through a real runtime/editor consumer before the
framework is considered delivered.

1. **Compose a Pawn or Character.** Use a `.fpsobj` Blueprint for mesh, collider/capsule, camera,
   movement, and optional genre components. A Pawn is the possessable gameplay body; Character is
   the capsule-and-movement specialization. Keep component values typed, validated, and serialized
   through the existing versioned Blueprint/migration path.
2. **Provide a Controller.** A PlayerController converts the configured input actions to commands
   and possesses a Pawn. An AIController makes decisions from supported gameplay interfaces and
   possesses the same Pawn contract. Possession owns the controller-to-pawn relationship; it does not
   duplicate movement or presentation code.
3. **Select rules in GameMode.** A versioned GameMode definition chooses default Pawn, Controller,
   and HUD Widget classes plus spawn/respawn policy. The level's World Settings override takes
   precedence over the project default. GameMode spawns at authored PlayerStart actors and possesses
   the selected Pawn.
4. **Publish shared match/player state.** GameState owns match-wide rules/state; PlayerState owns
   per-player score/team. Neither belongs to a HUD widget or a genre-specific controller.
5. **Choose a camera policy.** Camera Manager owns first-person, third-person spring-arm-with-
   collision, top-down, and orbit presentation modes and changes the active view target without
   changing Pawn movement.
6. **Add genre behavior as data-backed components.** A new genre should consume engine movement,
   camera, possession, and content services. FPS-specific hitscan, recoil, and first-person view-model
   code stays in `gameplay/fps/`; a third-person character should be able to use the same movement
   and animation foundations without carrying weapon behavior.

Required proof after those contracts are implemented: the starter FPS GameMode must preserve its
existing spawn, movement, weapon, HUD and reset behavior; a second third-person GameMode must spawn,
possess, walk and jump in an authored test level; automated tests must exercise both selections and
their movement. Editor Play and the sandbox must load the same definitions through ResourceManager.

## Implementation boundary and next work

Current `.fpsobj` components do not yet include Character, Camera, or Movement components, and the
runtime does not yet have Pawn possession, GameMode selection, GameState/PlayerState, PlayerStart, or
camera-manager modes. There is no `.fpsgamemode` asset, movement-tuning asset, World Settings
override, project default GameMode setting, associated Content Drawer/editor authoring flow, or
framework script nodes. Those are follow-up implementation work; adding declarations without the
runtime/editor paths and tests would be scaffolding rather than a gameplay framework.

When introducing those formats, keep them UTF-8 text with signature/version headers, reject unknown
versions and invalid references, migrate legacy documents in memory, and add round-trip/rejection
tests before exposing Create/Open editor actions. `.fpsobj` is currently v7 and scene is v19; any
component/World Settings change must use the next format version with minimal documented migrations.
