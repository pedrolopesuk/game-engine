# ADR 0034: Scene v8 - collider physics data and World Settings

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project

## Context

The physics slice (ADR 0027) added friction, restitution, surface id and collision channels to
colliders, but scene v7 only persisted shape, motion, the two collision switches and target for
plain scene actors, so editor edits to those fields would be lost on save. The post-process slice
(ADR 0032) added final-image controls with no persistent owner, so editor and packaged builds could
not agree on a level's look.

## Decision

- Scene format v8. `collider` records append `friction restitution surface layer mask`. The v7 -> v8
  migration (shared versioned-document framework) appends the engine defaults
  (`0.2 0 0 1 4294967295`), so every older scene loads unchanged. The loader rejects friction outside
  0..4, restitution outside 0..1 and a layer that is not a single channel bit.
- `WorldSettings` (engine-level, no renderer types) holds a `WorldPostProcess` block. It is written
  as an optional `world-post exposure tonemapper contrast saturation vignette` record after the
  header and validated with the renderer's ranges; scenes without it get the identity.
  `Scene::sameContent` compares it, so edits mark the scene dirty and are undoable.
- The editor shows collision as Unreal-style "Collision Enabled" (No Collision / Query Only /
  Physics Only / Query and Physics) over the two engine switches, an object channel and a
  "Responds To" list for the first eight named channels (other bits are preserved), plus the
  physics material. World Settings appear in the Inspector when nothing is selected.
- Editor Play and the sandbox apply `world().postProcess` through
  `renderer::postProcessFromWorld`, so the packaged game matches the editor.
- HUD and editor UI render after the composite pass, so post-processing affects only the scene.

ADR 0043 later adds the optional trailing FXAA value and changes defaults for scenes without a
`world-post` record to ACES-fitted tonemapping and FXAA-on. Authored legacy grade values remain intact.

## Consequences

- Saving any older scene in the editor rewrites it as v8 (one-way, intentional).
- Channel names are editor presentation only; gameplay still depends on bit 0 (world).
- Remaining: collision presets, per-channel Block/Overlap/Ignore responses, post-process volumes.
