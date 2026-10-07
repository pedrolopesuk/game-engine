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

## Amendment (2026-10-07): Plane is a closed slab

- `builtin:plane` now generates the same closed unit box as the cube instead of a single-sided
  XZ quad. Create > Shape > Plane still spawns scale (10, 0.02, 10) with a static Box collider, so
  the visible thickness is Scale Y and mesh, collider, placement bounds (ADR 0041) and picking
  are the same box. Set Scale Y to give the plane any thickness.
- Reason: the selection outline is an inverted hull (reversed winding, front-face culled, 4 px
  screen-space expansion). A single quad's hull is coplanar with the quad, so it z-fought from
  above and filled the whole plane from below. A closed box has real back faces; thin scaled
  cubes outline cleanly from above, below and at grazing angles (the 2 cm default leaves ample
  depth separation; only near-zero scales could still z-fight).
- The quad also rendered at local y = 0 while its collider spanned +/- half Scale Y, so it looked
  1 cm lower than where it collided. Existing scenes keep the `builtin:plane` id and now render
  as a thin slab of their saved Scale Y.
