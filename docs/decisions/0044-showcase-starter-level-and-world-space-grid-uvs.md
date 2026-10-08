# ADR 0044: Showcase starter level and world-space grid materials

- Date: 2026-10-08
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Scope: showcase/level starter-scene slice

## Context

The project-backed starter scene still presented a green checker arena with a sparse set of plain
cuboids. The project already contains Kenney's CC0 Blaster Kit models and Prototype Textures, and the
renderer now has scene-owned directional lighting, sky, shadows and FXAA (ADR 0043). The showcase needs
to use those existing assets while preserving authored target identity, physics, navigation, and the
existing Player/Combat runtime.

## Decision

- Replace the starter scene content in place and save it as current scene format v12. Keep target
  collision IDs 1, 2 and 3 and the existing Banner, Signal and StarterBot stable scene IDs. The level
  provides a meter-scaled light-grey grid floor, low boundary walls, darker cover/tall blocks, a target
  backstop and orange shooting accents, a raised platform with a ramp and five stair treads, three
  Kenney crate sizes, and four Dynamic practice cubes. The default player spawn remains at the existing
  `(0, 0, 3)` physics-world spawn, over the expanded collidable floor.
- Keep Training Target Blueprint instances and its `OnHit` ScriptComponent. Its mesh is now Kenney's
  `target-small.glb` with the CC0 orange grid material. Kenney crate and target source meshes are
  loaded through `ResourceManager`; static `.glb` and `.gltf` paths are therefore valid for a typed
  Blueprint `MeshComponent`, in addition to existing `.fpsmesh` references. No third-party mesh types
  cross the engine boundary and no asset conversion is required. Every visible starter mesh, including
  the existing bot and animated banner, now has an explicit project texture rather than inheriting the
  fallback checker material.
- Use the existing `Light/texture_02.png` family for the floor and dark-tinted structures, the
  `Dark/texture_02.png` family for crates, and `Orange/texture_02.png` for target/accent roles. The
  scene fragment shader uses normal-weighted triplanar projection from world position. One texture
  repeat spans eight world meters, matching the selected prototype maps' eight subdivisions to
  approximately one-meter grid cells independent of entity scale and imported mesh UVs. Existing
  per-entity `tiling` scales that world-space frequency.
- Set the starter scene sun to a lower elevated angle for long readable shadows. Set the editor's
  initial free-fly camera to an elevated three-quarter overview that includes the target lane and
  traversal geometry. Keep the existing runtime bot-navigation overlay enabled at reduced opacity so
  it remains diagnostic without dominating the new materials.
- Dynamic practice cubes use the existing scene collider/body path with authored mass 3 kg,
  restitution 0.35, damping 0.08, gravity enabled, and the ADR 0036 moving-body collision behavior.

## Alternatives considered

- **Keep the checker texture and only change tint:** rejected because it preserves the current noisy,
  low-contrast first impression and does not exercise the already-reviewed CC0 content.
- **Convert all GLBs to `.fpsmesh` ahead of time:** rejected because ResourceManager already imports
  static GLB/glTF sources directly; conversion would create redundant derived files and a separate
  regeneration burden.
- **Scale UVs from local mesh dimensions:** rejected because non-uniform entity scale and varied GLB
  UV layouts cannot maintain square world-sized cells. World-position box projection preserves the
  square grid and uses the existing per-draw push constants.

## Consequences and limits

- Grid appearance is stable in world meters across stretched boxes, but the shader intentionally
  ignores authored mesh UVs for the scene material and may blend projection axes at rounded/diagonal
  surfaces. Three texture samples are used per shaded scene pixel; this starter-scene cost is not yet
  benchmarked on declared reference hardware.
- The current navigation baker accepts static box colliders. The ramp and stair geometry use that
  same authored collision representation; dynamic practice cubes are excluded from the bake.
- The sandbox continues to draw its loaded navigation mesh as a translucent diagnostic overlay, now
  at lower opacity; the baked navigation remains the bot's live path-query source.
- All referenced Kenney assets were already in the project. Their CC0 license texts and source/author
  entries remain in the adjacent third-party folders and `LICENSES.md`; no download or dependency pin
  was added.

## Verification

- The source project has a newly baked `assets/navigation/scenes/starter_arena.fpsnav`. Updated
  `integration.starter-project` checks current scene load/save, the default grounded spawn, stable
  target IDs and ScriptComponent hit dispatch, explicit texture assignments and ResourceManager GLB loading, Dynamic cube
  mass/restitution and simulated motion, bot behavior and obstacle routing.
- Debug CTest passed **39/39**; Release CTest passed **39/39**; Release `--gpu-tests` passed **41/41**
  with strict Vulkan validation. `renderer-visual-test.ps1` passed its project-texture, target/floor
  color, and clean-shutdown assertions. `editor-visual-test.ps1 -ExerciseShowcase` passed, preserving
  the authored scene across editor Play/Stop and capturing a real sandbox Play session.
- `clang-format` 20.1.8, `python scripts/check-format.py`, and `git diff --check` pass. Retained visual
  evidence: `docs/agent/screenshots/level-editor.png`, `level-sandbox-play.png`, and
  `level-renderer-polished.png`. The screenshots were inspected after capture.

## Pending human verification

Review this map/material trade-off, inspect editor Play/Stop preservation and native sandbox traversal,
shooting and reloading, and assess the three-sample triplanar cost and one-meter grid readability on the
target Windows/Vulkan hardware.
