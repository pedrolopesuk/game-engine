# ADR 0048: Data-driven physical materials, effects, sound cues and BF-style destruction

- Date: 2026-10-08
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

ADR 0046/0047 hardcoded bullet-effect looks and pool sizes in C++, guessed impact surfaces from
entity names ("crate" => wood) and defined destruction presets in code. The user asked for
Unreal-level data-driven design and Battlefield-style destruction settings.

## Decision

- **Asset schema (`engine/scene/asset-schema.hpp`).** Each asset struct declares its fields once
  through `visit`; the same description drives the text reader (fields keyed by name, any order,
  defaults for omitted fields, unknown/duplicate fields rejected), writer, range/reference
  validation, dependency listing and the editor forms.
- **New versioned text assets (all v1, `engine/scene/gameplay-assets.*`):**
  - `.fpsphysmat` (`fps-physical-material`): name, surface type, friction, restitution, density,
    impact/decal effects, impact/footstep/break cues, penetration depth and kept damage, and a
    damage multiplier per `DamageType` (bullet, high-calibre, explosive, melee, impact).
  - `.fpsfx` (`fps-effect`): sound cue, delay, volume, per-spawn scale jitter and up to 16
    `emitter ... endemitter` blocks (tracer/flash/burst/decal; mesh; probability; count, delay,
    lifetime and size ranges; colour/emissive/scale over life; shade jitter; direction mode;
    speed, spread, normal bias, upward, gravity, drag, velocity stretch, offset, spin, volume
    spawn, scale with extent).
  - `.fpscue` (`fps-sound-cue`): wav variations, round-robin/random, volume and pitch ranges,
    distances, attenuation, bus, priority, spatial, max speed-of-sound delay.
  - `.fpsdestruct` (`fps-destruction-preset`): mode (Fracture, Dent, Cells), health, impulse
    threshold, Damaged stage threshold/tint/swap mesh/effect, dent and dust effects, break cue,
    cell size/budget/health/hit radius, anchoring, support distance, collapse delay, fragment
    count/shape/splinter/size range, inherit velocity, spread, break impulse, mass scale, debris
    lifetime/fade, persistence (Fade/Persist/Despawn) and debris collision.
  - `assets/project.fpssettings` (`fps-project-settings`): default physical material, tracer,
    flash-part, particle, decal and delayed-sound pool caps, and the level debris budget.
  - `ResourceManager` kinds `PhysicalMaterial`, `Effect`, `SoundCue`, `DestructionPreset`,
    `ProjectSettings` (text snapshots, ids `physmat://`, `fx://`, `cue://`, `destruct://`,
    `settings://`); `AssetRegistry` inventories, validates (including missing references) and
    rewrites references on rename.
- **Components and migrations.**
  - `.fpsobj` v3: name-keyed component fields; `ColliderComponent::physicalMaterial` replaces
    `surface-id`; `DestructibleComponent` = enabled, preset, health scale, anchor override
    (Preset/Anchored/Free), cell-size override; new `ExplosiveComponent` (radius, damage, falloff,
    impulse, delay, effect, sound, shake); `WeaponComponent` adds damage type, muzzle/tracer/casing
    effects, tracer-every-N, fire/dry-fire/reload cues, shake and FOV kick. v2 -> v3 maps surface
    ids 1..5 to `physics/materials/{concrete,wood,metal,flesh,glass}.fpsphysmat` (0/unknown =
    project default) and ADR 0047 materials to `destruction/{glass,wood,concrete,metal}.fpsdestruct`
    with `health-scale = health / old preset health`; other inline tuning now lives in the preset.
  - Scene v14: the collider line drops the surface token and every entity ends with
    `destructible`, `explosive` and `physical-material` records; v13 migrates as above. Instances
    may override the Blueprint's material, destructible and explosive.
  - `Collider::surfaceId` remains only as a runtime slot assigned at Play; never serialized.
- **Runtime.**
  - `GameplayContent` loads settings and every reachable asset once at Play start, resolves
    integer handles (no per-frame path hashing), assigns surfaces only from materials (explicit
    reference, else the project default; no name guessing) and applies material friction,
    restitution and density. Missing assets are diagnostics, never fatal.
  - `EffectSystem` is the generic Niagara-lite runtime with pool caps from settings; it owns the
    delayed-sound queue. `WeaponFeedback` only orchestrates weapon/material references, shake and
    the hit marker. `SoundCuePlayer` replaces the hardcoded weapon audio mapping.
  - `Combat` penetration per material (probe + back ray, at most two penetrations; continued
    segments carry the kept damage fraction).
  - `Destruction`: damage-type multipliers; Intact -> Damaged -> Destroyed stages; Dent mode;
    Cells mode with local damage, merged static cell runs rebuilt on change, 0-1 BFS connectivity
    from anchored cells (vertical free, horizontal cost 1, limited by support distance; free
    objects keep the largest island) and delayed collapse; static objects resting on a destroyed
    one collapse; explosives detonate after their fuse with falloff damage (chain reactions),
    impulses, effect, cue and camera shake; debris budget and persistence from data.
- **Editor.** Physical Material picker in Collision (and instance override section), Destruction
  preset + overrides, Explosive section (single and multi-select edit), Blueprint components and
  weapon effect/cue pickers; schema-generated asset editors for all five types (emitter list
  editing), opened by double-click/context menu in the Content Drawer and created from its
  Create menu.
- **Content.** Sandbox ships 8 materials, 22 effects, 18 cues (all CC0 clips from
  `third-party/weapon-audio`), 7 presets and project settings; every arena collider has a
  material; barrels dent or explode; a U-shaped breach ruin (two concrete cell walls, one plank
  cell wall, an explosive barrel) stands south of the spawn. Centre cover is unchanged;
  navigation was rebaked.

## Consequences

- No new dependencies. The explosion cue reuses CC0 concrete-break/impact-metal clips pitched
  down; no dedicated explosion recording ships.
- Cells are axis-aligned boxes in the object's frame and render as built-in cubes (world-space
  triplanar textures keep them seamless); imported meshes cannot be cell-split. Bot worlds and
  baked navigation still ignore runtime destruction. Explosions do not damage the player or
  targets. Asset editors have no live preview; edits apply at the next Play.

## Verification

`gameplay.content-assets` (formats, round-trip, rejection, registry, missing assets, settings
fallback, penetration), `gameplay.weapon-feedback` (asset-driven counts/lifetimes/caps, delays,
materials-only surfaces, tracer-every, reload cues, cue playback), `gameplay.destruction`
(multipliers, stages, local cells, structural collapse, support distance, free islands, object
support, explosion chain, dent, budget, persistence, scene v13 and Blueprint v2 migration,
starter level), plus updated scene/game-object/starter-project tests.
