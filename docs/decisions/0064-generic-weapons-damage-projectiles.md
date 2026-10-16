# ADR 0064: Generic weapons, damage and projectiles (FPS first consumer)

- Date: 2026-10-16
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0046 (hitscan feedback), ADR 0048 (data-driven content), ADR 0052 (weapon data
  assets), ADR 0056 (gameplay runtime ownership), ADR 0057 (generic gameplay framework)

## Context

Weapon behavior was still a single full-auto hitscan path: `WeaponFireMode` had one value
(`Hitscan`), `Combat` fired while the trigger was held, reload was one fixed duration, and there
was no simulated projectile, no ammo asset, no generic damage application and no fire-mode or
spread/recoil model. The slice asks for generic weapons and inventory with FPS as the first
consumer. The engine rule is "generic systems first"; the FPS `Combat`/`Player` remain the only
combat consumers for now.

## Decision

- **Gameplay stays on the `.fpsobj` WeaponComponent, not `.fpsweapon`.** ADR 0052 deliberately
  separates the gameplay definition (`.fpsobj` WeaponComponent) from the presentation Data Asset
  (`.fpsweapon`). Fire modes, RPM, ammo/projectile references, reload modes and spread/recoil are
  simulation state, so they extend `WeaponComponent` (`.fpsobj` **v10**) rather than the
  presentation asset. `.fpsweapon` is unchanged in this slice; its ADS presentation fields remain
  future work.
- **`.fpsammo` (`fps-ammo 1`)** names a round type with a reserve stack size, a per-round damage
  multiplier and a penetration depth. It is authored/validated in the editor and referenced by
  `WeaponComponent.ammoType`. Cross-weapon ammo *pooling* (shared reserve by type) is deferred;
  the asset is the stable identity and tuning for that later subsystem.
- **`.fpsprojectile` (`fps-projectile 1`)** describes a simulated round: speed, gravity scale,
  exponential drag, lifetime, collision radius, bounces, penetration depth, direct damage, damage
  type, optional radial radius/falloff and fuse, impact impulse, and `.fpsfx`/`.fpscue` impact
  references.
- **Generic damage system** (`engine/gameplay/damage.*`): pure point/radial application with a
  `(1 - d/radius)^falloff` radial curve (exponent 0 = full damage in radius), returned as events.
  It has no physics/renderer/FPS dependency and is the single future path for hitscan, projectiles
  and explosions.
- **Generic projectile system** (`engine/gameplay/projectiles.*`): a fixed-capacity pool of point
  ballistic states advanced one fixed tick at a time over `physics::World` raycasts. It integrates
  gravity and drag, expires on lifetime, detonates on fuse, reflects off surfaces up to a bounce
  count and passes through one surface when the authored penetration depth reaches an exit face.
  Every surface contact or fuse emits a `ProjectileEvent`; the consumer applies damage through the
  damage system and spawns `.fpsfx`/`.fpscue`/destruction responses, so projectiles reuse existing
  content instead of owning it.
- **Weapon state machine extension** (`Combat`): `WeaponTriggerMode` (`semi`/`burst`/`auto`) and a
  burst count, an optional rounds-per-minute cadence (0 = the legacy `fireInterval`), tactical and
  empty reload durations with optional tactical-reload cancel, deterministic spread (base + per-shot
  bloom with recovery) and deterministic recoil (per-shot pitch/yaw kick). `WeaponFireMode` gains
  `projectile`; in that mode `Combat` hands each round to an injectable spawn callback instead of
  raycasting. All new fields default to the prior full-auto/hitscan/straight-shot behavior, so
  existing `.fpsobj` v9 documents, scenes and tests load and behave unchanged.
- **Serialization/migration:** `.fpsobj` v10 adds the new weapon fields; v9 files migrate unchanged
  (omitted fields keep defaults). `.fpsammo`/`.fpsprojectile` are schema-driven text assets with the
  same `visit` reflection, round-trip and rejection coverage as ADR 0048/0052 assets. The editor
  authors them through the existing generic gameplay-asset windows and Create menu.

## Consequences

- Hitscan, projectiles and explosions all apply damage through one generic, deterministic API.
- Projectile simulation is bounded and allocation-free after construction (a fixed pool), and
  consumes the existing raycast/surface/physical-material data.
- Existing authored weapons keep their exact cadence, reload and straight-shot behavior because the
  new fields are behavior-preserving defaults.
- Spread and recoil are deterministic given the same weapon and seed; full curve-based recoil/spread
  patterns and ADS presentation tuning are deferred.
- The slice does not yet implement inventory slots, pickups/drops, weapon switching input,
  equip/holster animation hooks, health components or `.fpsgraph` damage events; those are separate
  follow-up work (see `docs/agent/status.md`).

## Inventory core

`engine/gameplay/inventory.*` is a pure, genre-neutral model: registered item definitions, stacked
fixed-capacity slots, add/remove/drop with weapon-in-hand reconciliation, and a holster/equip state
machine with per-item timings (retarget and cancel supported). It has no input, asset or FPS
dependency.

## Weapon switching and loadouts

`.fpsitem` (`fps-item 1`) is the data-driven item definition. `gameplay::Player::setWeaponLoadout`
installs carried weapons: each entry is an inventory item plus its resolved `WeaponComponent`.
Switching uses `Inventory` cycling and bucket selection, driven by the new `weapon-next`,
`weapon-previous` and `weapon-slot-1..9` actions. Holstered weapons keep their magazine and reserve,
and fire and reload are gated while a holster or equip runs. The loadout is reinstalled on Reset.
Input gained a `mouse-wheel-up`/`mouse-wheel-down` binding kind and digit keys. The starter loadout is
listed in `gameplay::starterWeaponItems` and shared by sandbox and editor Play. That list is a
stopgap: a project-settings field should replace it. Not yet done: pickup actors, equip/holster
animation hooks, per-weapon feedback audio (WeaponFeedback still uses the starter weapon),
grenades/throwables, and graph damage types and health events.

## Verification

`gameplay.weapons` covers `.fpsammo`/`.fpsprojectile` round-trip and rejection, `.fpsobj` v9 → v10
weapon migration, semi/burst/auto fire timing, tactical/empty reload and reload cancel, deterministic
spread/recoil, projectile ballistics/gravity, penetration, bounce, fuse detonation, and point/radial
damage falloff, and inventory stacking, drop, weapon cycling, equip/holster timing, retarget and
removal of the equipped weapon (`gameplay.inventory`). Debug, Release and Release `--gpu-tests` are required for acceptance.
