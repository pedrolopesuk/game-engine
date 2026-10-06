# ADR 0009: Scene hierarchy and world-transform boundary

- Date: 2026-10-05
- Status: Implemented M3 vertical slice
- Owner: Project owner; implemented through the coding-agent workflow

## Context

The editor needs genuine parent/child transforms and a nested Outliner. Scene v3 stores standalone
TRS entities. Rendering, picking and Jolt shapes consume position/positive scale/Euler rotation;
none can represent shear. Existing stable ids and value-copy Play separation must remain intact.

## Decision

Scene v4 introduced a parent id and local TRS for each entity. Parent 0 means root; older formats migrate
to roots. Resolve exact ancestor model matrices, then decompose to engine-owned world TRS. Reject
cycles, missing parents, nonfinite output and nonorthogonal world axes (shear). `worldEntities()`
produces standalone world-space copies with original entity/target ids for renderer and Player.
No library type crosses a boundary and no dependency/build pin changes are required.

Reparenting preserves world pose by default via inverse-parent conversion; callers can explicitly
retain local pose. Invalid operations roll back. Deleting a parent detaches children at their world
poses. Editor Details edits local transforms; viewport tools edit world transforms. Parent changes
participate in the existing scene snapshot history. Serialization validates the complete hierarchy
after parsing (so forward parent references work) and before writing.

## Alternatives and consequences

- Full affine matrices throughout rendering/physics would represent shear but require broader
  interface/shape changes. Deferred until a real content workflow needs them.
- Approximate componentwise TRS composition would silently distort children under rotated,
  nonuniformly scaled parents. Rejected in favor of explicit actionable errors.
- Cached hierarchy transforms would scale better; current small-scene value copies and bounded
  parent walks are simpler. Resolution is uncached and not a large-world performance claim.

The editor consumes resolved poses for rendering, picking, gizmos, camera framing, collision debug
and Play initialization. Runtime constructors still expect standalone world-space entities; callers
must resolve an authored hierarchy before crossing that boundary. Kinematic/dynamic body-to-scene
synchronization remains separate work. Scene v5 adds project-relative cooked mesh references and
cannot be loaded by older binaries. Existing
temporary-file replacement/concurrency limitations remain unchanged by this format extension.

## Verification

Scene tests cover nested inheritance, world-edit conversion, keep-world attach/detach, parent deletion,
serialization/migration, cycle/missing-parent rejection, shear rollback and matrix equivalence near
Euler gimbal lock. Actual Jolt raycasts verify a parent-transformed target moves its collider. Native
editor checks verify the Parent selector, nested rows, undo/redo and Play/Stop pose preservation.
