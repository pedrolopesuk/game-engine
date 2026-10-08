# ADR 0047: Destructible objects with per-material behaviour

- Date: 2026-10-08
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

The user asked for Chaos-like destruction with per-material settings for glass, wood, concrete
and so on. Shots already push dynamic props (ADR 0046), but nothing could break. The work needs
authored, versioned settings on actors and Blueprints, a runtime fracture that produces real
physics debris, bounded cost, and the same behaviour in the sandbox and in editor Play.

## Decision

- **Data.** `scene::DestructibleComponent` (`game-object-components.hpp`) has these fields:
  enabled, material (Glass, Wood, Concrete, Metal, Custom), health, fragment count (2..64),
  impulse threshold (N s, 0 = never), debris lifetime and fade, debris collision, mass scale,
  break impulse (m/s), spread (0..1), splinter (0..1) and fractures. `destructiblePreset()`
  fills the defaults: Glass 20 HP, 24 shards, wide spray, 4 s life. Wood is 120 HP with 10
  splintered planks. Concrete is 600 HP with 8 chunky pieces and a dust burst. Metal is 5000 HP
  and never fractures. `destructibleError()` is the single range check, used by the scene,
  Blueprint and runtime paths.
- **Blueprint `.fpsobj` v2.** `destructible` is a reflected component (`property-reflection`).
  The writer emits version 2 only when the Blueprint has that component. Every other Blueprint
  keeps its exact version-1 bytes, so it still loads in older builds. The v1->v2 migration is
  the identity. A v1 header that contains a `destructible` component is rejected.
- **Scene v13.** Each entity block ends with `destructible 0` or `destructible 1 <13 values>`
  before `end`. v12 migrates to `destructible 0`. `Entity::destructible` is optional. When
  empty, the resolved instance inherits the Blueprint's component. When set, it overrides the
  Blueprint for that instance (including a disabled override), and plain actors own it
  directly.
- **Physics (`physics::World`).** Added runtime `addBody` and `removeBody`: the same
  construction path as scene bodies, plus constraint, drag and impact cleanup. Also added
  `bodyTransform`, `bodyCount`, and contact impact reporting: a Jolt `ContactListener` records
  the strongest newly added contact impulse per opted-in body. The impulse is relative normal
  speed times reduced mass. Capacity rose from 64 to 1024 bodies and from 128 to 4096 pairs and
  contacts. The new debris layer collides only with static and target geometry. It never
  blocks the character, other movers or queries.
- **Runtime (`gameplay::Destruction`, `fps_player`).** `Player` owns one instance and ticks it
  on its fixed 60 Hz step after combat. Hit shots deal the weapon's damage.
  `applyRadialDamage` covers future explosions. One impact above the threshold breaks the
  object outright (Chaos strain); impacts in the first 0.5 s of play are ignored as settling.
  - The fracture removes the source body and slices its box deterministically (largest piece
    first, cut axis weighted by size², grain axis down-weighted by splinter). The resulting
    convex boxes fill the volume exactly and keep the source rotation, texture and tint.
  - Each box becomes a Dynamic body. Its mass is its volume share of the material density (or
    of the authored Dynamic mass) times the mass scale. Its velocity is outward from the hit,
    randomised by spread, plus the bullet direction and the inherited velocity, with random
    spin.
  - Particles: glass slivers, wood splinters, concrete grit plus swelling dust, metal sparks.
  - Sounds: new CC0 `SoundCue::GlassBreak/WoodBreak/ConcreteBreak`. Metal plays
    `ImpactMetal`, then dents and resets its health instead of breaking.
- **Bounds.** At most 256 live fragments (the oldest are evicted together with their bodies)
  and 192 particles. Debris shrinks over its fade window, then its body is destroyed.
- **Apps.** `PlayerFrame::destruction` carries every broken id, the debris render entities,
  this frame's break events and sounds. The sandbox removes broken ids from `runtimeEntities`
  and the editor destroys them in `runtimeScene`. Both append the debris to the presentation
  entities and play the sounds through `WeaponAudio`. Both runtime copies are rebuilt on
  Return/Stop, so authored data never changes.
- **Weapon feedback.** Destructibles classify impacts by material (new `SurfaceKind::Glass` and
  surface id 5). Breakable ones get no bullet holes, which would float after the break.
- **Editor.** The Details panel has a Destructible section. Plain actors get a checkbox;
  Blueprint instances get an Override checkbox and otherwise see the inherited values
  read-only. The Material Preset dropdown refills every field, and every field stays editable.
  Multi-selection shows mixed values and copies only the edited fields (`multi-edit.hpp`). The
  Blueprint inspector can add, edit, reset, copy and paste the component.
- **Level.** The small, medium and wide crates and the four physics crates are Wood, the low
  concrete barriers are Concrete, and three new Glass panes (`arena-glass-pane.fpsobj`) stand
  in the west lane. `CenterCoverCrate` carries a disabled override, and the centre cover
  Blueprint is untouched, so the bot LOS and navigation tests keep their layout. Navigation
  was rebaked for the new panes.

## Consequences

- Fragments are boxes from slicing the bounding box, not slices of the render mesh. Round or
  hollow meshes (barrels) break into blocks. Mesh-plane slicing needs a CPU mesh clipper and
  per-fragment GPU meshes. That is deferred.
- One-shot break, no partial damage states, cracks or connection graphs (Chaos clusters).
  Health does not regenerate except for the Metal dent reset. `F` (restart) keeps objects
  broken; Return/Stop restores them.
- The bot's private physics world and the baked navigation do not see breaks: a broken crate
  still blocks bot sight lines and paths until the session restarts.
- The extra pose lookups and debris render entities are bounded by the pools; the larger Jolt
  capacity costs a little memory per `World`.

## Verification

`gameplay.destruction` covers preset defaults and range checks, fracture count, volume
coverage, containment, no overlap, determinism, splinter elongation and pane thickness. It
also covers damage and shot breaks with body replacement and inherited texture/tint, outward
debris that lands on the floor, impulse breaks (glass breaks, concrete holds, settling grace),
the 256 cap with oldest-first eviction, fade and expiry with body cleanup, non-colliding
debris, the metal dent, radial damage, the scene v13 round-trip and v12 migration with bad
records, the Blueprint v2 round-trip, v1 bytes, v1 rejection and instance override, and a
starter level that has wood, glass and concrete and that nothing breaks on its own.
