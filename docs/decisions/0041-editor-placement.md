# ADR 0041: Editor placement - Solid in Editor, Drop to Surface, Surface Snap

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: editor authoring follow-up (ADR 0040 built-in shapes, ADR 0034 colliders)

## Context

Blocking out levels meant pushing actors through walls and floors with the Move gizmo and then
nudging them back by eye. Authors need placement that respects existing geometry without running
physics in the editor.

## Decision

- `scene::Entity::solidInEditor` (default false). Scene format v11 ends every entity block with
  an `editor <0|1>` record; the v10 -> v11 migration (shared versioned-document framework) inserts
  `editor 0`, so legacy scenes load unchanged. Malformed values are rejected. Play, physics, the
  sandbox and Blueprint resolution never read it. It is per scene instance, so `.fpsobj`
  Blueprints and property reflection do not carry it (a placement aid is not part of a reusable
  object definition).
- Inspector: the existing collapsed "Advanced" section gains a "Solid in Editor" checkbox with a
  tooltip; it is an ordinary inspector edit (one undo entry).
- Pure helpers in `projects/fps-editor/placement.hpp` (unit test `editor.placement`):
  - `placementBounds`: world AABB of the oriented unit box the mesh/picking already assume; a
    Sphere collider uses its exact ellipsoid bounds. Rotated boxes are enclosed conservatively
    (OBB -> AABB); capsules use the box.
  - `sweepAabb` / `clampMove`: the dragged subtree's bounds are swept along the move delta
    against every Solid-in-Editor actor outside the subtree, stopped at first contact, and the
    remaining motion slides along the contact face (up to four contacts per move).
  - `constrainOverlapping`: an actor that already penetrates a Solid one is never pushed out; only
    the delta component that would deepen penetration along the least-penetration axis is removed.
  - `placementCollisionActive`: clamping applies to translation only; Alt held during the drag
    bypasses it. Rotation and scale are never clamped (they could otherwise become impossible to
    undo by dragging, and OBB-vs-OBB rotation sweeps are out of scope).
  - `dropDistance`: Drop to Surface rests the selection's bounds bottom on the highest visible
    bounds top below it whose XZ footprint overlaps; bounds the selection already penetrates are
    ignored.
  - `raycastSurfaces` / `placeOnSurface`: Surface Snap ray-casts the visible actors' oriented boxes
    (excluding the selection subtree). Axis-aligned faces keep the rotation and rest the bounds on
    the face (bottom on the hit point for floors; walls and ceilings rest along their normal).
    Faces of rotated boxes (non-axis normals) align local +Y to the normal (no yaw) and rest the
    unit-box bottom on the hit point. Picking is bounds-based, so a sphere's empty corner is a
    surface.
- Gizmo integration: the Move drag captures bounds, Solid obstacles and surface candidates when
  it starts; the drag remains one undo entry. Keyboard nudges do not exist yet, so only the gizmo
  is clamped.
- Drop to Surface: End key (viewport), Edit menu, command palette (Edit) and actor context menu.
  One undo entry; a status message when nothing is below or it already rests.
- Surface Snap: a footer toggle beside grid snap (same 28 px tool button, new vector icon), Edit
  menu and palette entry, persisted as an optional trailing field of `editor-layout.cfg` (older
  files read as off). When on, the Move gizmo shows a centre square; dragging it places the
  selection on the surface under the cursor. Axis handles keep their normal behaviour.

## Consequences

- Saving any older scene rewrites it as v11 (one-way, intentional).
- Clamping is AABB-based: rotated Solid actors block a slightly larger region than their mesh.
- Alt+LMB still orbits when pressed before the drag starts; press Alt after grabbing the handle.
- Surface Snap does not apply Solid clamping or grid snap while placing.

## Amendment (2026-10-07): contact slop and overlap rule

- Bug: a plane created through four Solid table legs could not be moved up onto their tops. For
  an overlapping box the old rule blocked motion toward the obstacle centre along the axis of
  least penetration; for a thin plane that axis is always its thickness (Y), so the plane was
  frozen vertically toward the legs' centres.
- Fix: an already-overlapping box may make any move that does not increase its overlap depth
  (least per-axis overlap), checked per axis and for the whole delta at the end point. It is
  still never pushed out and never driven deeper, and can always back out.
- A 0.1 mm contact slop (`contactSlop`): faces within it count as touching, not penetrating, so
  an object stopped flush (float error either way) slides along the surface and moves away, and
  touching side faces of neighbouring Solid actors never block sliding. Stops remain flush
  (zero gap).