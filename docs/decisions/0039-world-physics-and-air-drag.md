# ADR 0039: Scene v10 - world physics and air drag

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: physics layer follow-up (ADR 0034 world settings, ADR 0038 body physics)

## Context

Every scene fell at a fixed -9.81 m/s^2 and nothing felt air resistance, so authors could not
build low-gravity levels, underwater rooms or feathers that fall slower than anvils. Bodies also
always started at rest.

## Decision

- `scene::WorldSettings` gains `WorldPhysics { gravity = -9.81 (m/s^2, -100..100), airDensity =
  1.225 (kg/m^3, 0..2000) }`. Collider data (`scene::Collider`, Blueprint `ColliderComponent`)
  gains `dragCoefficient` (0..5, default 0 = no drag) and `initialVelocity` (m/s, each axis
  -1000..1000, default 0). The component stores the velocity as three scalars so reflection can
  address them (`drag`, `initial-velocity-x/y/z`, category "Physics").
- Defaults keep older content bit-for-bit: drag only acts when both air density and the body's
  drag coefficient are above zero, and the default coefficient is 0.
- Scene format v10: `collider` records append `drag vx vy vz`; the v9 -> v10 migration (shared
  versioned-document framework) appends `0 0 0 0`. A new optional `world-physics gravity density`
  record is always written; files without it get the defaults. The loader and Blueprint
  validation reject out-of-range values.
- `physics::World` takes the values through `CharacterSettings::world` (engine-owned; no Jolt
  types escape). Scene-built worlds call Jolt `SetGravity` with the world gravity; the player
  character keeps integrating its own tuned gravity (`player.cfg`), so movement feel is unchanged.
  `gameplay::Player` forwards the scene's World Settings, which is the shared path for editor Play
  and the sandbox.
- Air drag: before every fixed step each active Dynamic body with drag gets the force
  `F = -0.5 * rho * Cd * A * |v| * v`. It is a force, so equal-size bodies feel equal drag and the
  heavier one decelerates less (falls faster). Reference area `A`
  (`physics::dragReferenceArea`): box = mean of the three face areas (orientation-independent
  approximation), sphere = pi r^2, capsule = mean of end-on and broadside projections.
- Initial velocity is set on the Jolt body creation settings, so it applies once when Play builds
  the world. `World::bodyVelocity(entity)` exposes linear velocity for tests and tools.
- Editor: World Settings (Inspector, nothing selected) gets a "Physics" section (Gravity, Air
  Density with 0 / 1.225 / ~1000 guidance, Reset). The Collision > Physics subsection (Dynamic
  only) adds Drag Coefficient and Initial Velocity using the shared drag-field helpers.

## Consequences

- Saving any older scene rewrites it as v10 (one-way, intentional).
- Drag uses a fixed reference area; no orientation-dependent area, lift or angular drag.
- Gravity is vertical only; the character ignores World Settings gravity by design.
- Kinematic/static bodies ignore drag and initial velocity (kept in data so Motion toggles are
  lossless).
