# ADR 0036: Dynamic body write-back and material combine rules

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: physics layer follow-up (scene v8 collider motion/material)

## Context

Scene v8 colliders can be Dynamic, but `physics::World` simulated dynamic bodies without any path
back to rendered entities, and scene bodies shared a layer that never collided with itself, so a
dynamic box fell through static floors. Friction/restitution were already copied into Jolt body
settings, but the pairwise combine rule was implicit.

## Decision

- Dynamic/kinematic scene bodies use a dedicated moving object layer that collides with static,
  target and other moving bodies (and with character/query casts).
- `World::dynamicBodyTransforms()` returns engine-owned `BodyTransform` values (entity id, world
  position, scene-convention Euler rotation) for every non-static scene body; no Jolt types escape.
- `PlayerFrame::bodies` carries them; `gameplay::applyBodyTransforms` is the single write-back used
  by editor Play (runtime `Scene` copy) and the sandbox (runtime entity vector). Only position and
  rotation change; the authored document is never written, so Stop/Return restores authored poses.
- Combine rules are set explicitly: friction = sqrt(f1 * f2) (geometric mean), restitution =
  max(r1, r2). Max lets a restitution-1 body bounce on a default 0-restitution floor.
- A Dynamic collider with physics collision disabled is held Kinematic (a dynamic sensor would
  fall forever), so query-only entities never move on their own.

## Consequences

Bounce visibly follows the bouncier material. Write-back takes the latest fixed-step pose (no
render interpolation yet). The player's Reset key does not reset dynamic bodies; returning to the
menu / stopping Play does.
