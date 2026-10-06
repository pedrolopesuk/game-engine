# 0008 — Hitscan rifle, targets and HUD overlay

- **Status:** implemented and automated checks passing; native/manual firing acceptance open
- **Date:** 2026-10-04
- **Owner/approval:** project owner confirmed movement, then approved continuing the M2 loop

## Context and decision

Task 7 requires raycast firing, targets with health, cadence/ammo/reload, a crosshair and visible
hit feedback, with shots damaging a target only once and world geometry blocking them. Reuse the
existing Jolt world for actual raycasts rather than a parallel collision path.

`World::raycast` wraps the Jolt narrow-phase query on the character query layer and reports the
nearest hit's distance and target id, reading body user data under a body lock. Targets are static
bodies on a new target layer that the player query collides with and are generated from the same
`scene::arenaTargets` data the renderer draws, so render and collision cannot drift.

`fps_gameplay::Combat` owns `WeaponConfig`, `WeaponState` and `TargetState` and advances exactly one
fixed tick per call. Cadence uses a cooldown counter compared against simulation time, never render
dt; reload is manual or empty-triggered and transfers `min(missing, reserve)`. A valid target hit
applies damage once; a target that reaches zero health stays down. `Player` owns `Combat` so combat
shares the movement fixed step, buffers the reload press like jump/reset, and clears it on focus loss.

Versioned `weapon.cfg` mirrors the player config policy: canonical asset root, bounded read, required
version and fields, strict ranges, unknown keys/versions rejected. No new dependency is introduced.

The renderer gains a minimal screen-space overlay pipeline: no vertex buffer, a `gl_VertexIndex`
quad of two triangles, a 32-byte push constant and depth test disabled, drawing a crosshair and a
larger red hit-marker. `setHud` and `setTargetTints` are the only new public renderer inputs and use
engine types only. `RendererStats::drawCalls` now counts scene draws (14 with targets) separately
from overlay draws.

## Alternatives, consequences and limits

A separate CPU collision/physics world was rejected: it would duplicate geometry and could disagree
with movement collision. A full ImGui or bitmap-font HUD was deferred; the initial crosshair is a
real GPU overlay and numeric ammo/health/kills appear in the window title, but drawn text/health bars
are not implemented. Spread, recoil, falloff, penetration, hit regions, weapon switching and network
authority are out of scope for this slice and documented in the validation report.

Overlay shaders are original GLSL compiled by the same `glslc` step. Target boards are original arena
data at a raised height so they do not obstruct ground movement. Native keyboard automation is still
blocked by Windows foreground focus; no focus bypass was added, so manual firing/reload confirmation
remains open.
