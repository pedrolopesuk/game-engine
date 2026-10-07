# ADR 0038: Scene v9 - body physics (mass, damping, gravity)

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: physics layer follow-up (ADR 0034 collider data, ADR 0036 dynamic bodies)

## Context

Dynamic colliders (ADR 0036) always used Jolt's automatic mass, default damping and full gravity,
so authors could not make a heavy crate, a floating pickup or a slowly drifting body.

## Decision

- Collider data (`scene::Collider` and the Blueprint `ColliderComponent`) gains Unreal-style body
  physics: `massKg` (0 = automatic from shape volume at 1000 kg/m^3; otherwise 0.01..100000 kg),
  `linearDamping` and `angularDamping` (0..10, default 0.05 = Jolt default) and `enableGravity`
  (default true).
- Scene format v9: `collider` records append `mass linearDamping angularDamping gravity`. The
  v8 -> v9 migration (shared versioned-document framework) appends `0 0.05 0.05 1`, so every older
  scene loads unchanged. The loader rejects out-of-range values and gravity other than 0/1.
- `.fpsobj` collider components carry the fields through the reflection descriptors (`mass`,
  `linear-damping`, `angular-damping`, `gravity`, category "Physics"); legacy records that end
  early keep the defaults. Blueprint validation rejects the same ranges.
- `physics::World` applies them to Dynamic bodies only: `EOverrideMassProperties::CalculateInertia`
  with the explicit mass, Jolt damping, gravity factor 0/1. `World::bodyMass(entity)` reports the
  effective mass; `physics::automaticBodyMass(entity)` computes the automatic mass without a world.
  No Jolt types escape.
- The editor Collision section shows a "Physics" subsection only for Motion = Dynamic: Mass (kg)
  with an Override checkbox (unchecked shows the automatic mass for scene actors, "Auto" for
  Blueprint components which have no scale), Linear/Angular Damping and Enable Gravity. Edits use
  the existing collider undo/dirty path; the inherited Blueprint view is read-only.

## Consequences

- Saving any older scene in the editor rewrites it as v9 (one-way, intentional).
- Fields are ignored for Static/Kinematic bodies (kept in data so toggling Motion is lossless).
- Automatic mass uses local entity scale, matching how bodies are built today.
- Remaining: center-of-mass offset, per-axis locks, sleep tuning, continuous collision.
