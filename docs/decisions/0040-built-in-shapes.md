# ADR 0040: Built-in primitive shapes

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: editor authoring follow-up (scene mesh references, ADR 0034 colliders)

## Context

The only mesh available without importing a model was the built-in cube (empty `meshAsset`).
Blocking out levels needs spheres, cylinders, capsules and floors.

## Decision

- `engine/scene/builtin-shapes.hpp` defines `BuiltinShape { Cube, Sphere, Cylinder, Capsule,
  Plane }` and reserved ids `builtin:cube|sphere|cylinder|capsule|plane`. The legacy empty
  reference stays the cube. Scene load/save reject unknown `builtin:` ids. No format version bump
  is needed for the reference itself (it rides in the existing `asset` record, landing with v10).
- `resources::generateBuiltinMesh(shape)` builds the geometry procedurally: centred in the unit
  cube, unit outward normals, counter-clockwise outward winding (same as the cube, required by the
  selection hull), 0..1 UVs, 32 segments. The capsule is authored for a 1:2:1 actor scale (caps of
  local height 0.25) so it matches a Capsule collider at the default spawn scale. The plane is a
  single-sided XZ quad facing +Y.
- The renderer generates Sphere/Cylinder/Capsule/Plane once at startup and keeps them for its
  lifetime (project cache clears never release them); `builtin:cube` and empty share the existing
  cube buffer. Built-in ids never go through the resource manager.
- Editor: a "Create" menu (native menu bar, command palette category "Create", and the Outliner /
  viewport right-click "Create > Shape") spawns each shape at the Add Actor spawn point with a
  static collider: Cube/Cylinder -> Box (no cylinder collider exists; a box keeps the flat ends
  standable), Sphere -> Sphere, Capsule -> Capsule at scale (1, 2, 1), Plane -> thin Box at scale
  (10, 0.02, 10). The Rendering section's Static Mesh is a picker listing the built-in shapes plus
  the current project mesh. Outliner/Inspector treat built-in ids as primitives.
- Picking keeps the existing local unit-box test; every shape fits that box, so selection works.

## Consequences

- Blueprint mesh components still accept only `.fpsmesh` resources (built-in ids are scene-only).
- Picking is bounds-based: clicking a sphere's empty corner still selects it.
- Non-uniform scale stretches sphere/capsule caps (scale-only renderer transform).
