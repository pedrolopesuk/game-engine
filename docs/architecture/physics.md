# Physics architecture

`fps::physics::World` owns the Jolt instance, scene-created bodies, the existing `CharacterVirtual`
player capsule, and the 60 Hz update. Jolt headers and object/layer/constraint types remain private to
`engine/physics`; gameplay consumes engine-owned value types from `world.hpp`.

## Queries

`QueryFilter` has a single-bit query layer, a bit-mask of candidate body layers, and an optional
stable scene entity id to ignore. A collider is eligible when it has queries enabled and both sides
agree: `(body.layer & query.mask) != 0` and `(query.layer & body.mask) != 0`. The default collider is
layer bit 0 and accepts every query layer. Existing `raycast(origin, direction, distance)` remains a
compatibility overload; Combat and Bot use the descriptor overload with the same defaults. Raycast,
sphere/capsule sweep and sphere overlap return stable entity/target ids and material metadata.
Overlap results are sorted by entity id and then target id for deterministic caller order.

## Collider material and compatibility

The reflected `.fpsobj` `ColliderComponent` authors friction (0..4), restitution (0..1), surface id,
single-bit layer and layer mask. Defaults are friction 0.2, restitution 0, surface 0, layer 1 and mask
`0xffffffff`, preserving Jolt defaults and prior unfiltered gameplay. The fields are trailing records
in version-1 `.fpsobj`; old collider records load with those defaults. The current Scene v7 collider
record is unchanged; blueprint resolution carries its collider values into transient runtime entity
metadata.

Jolt body creation applies friction/restitution. Surface id is returned by the engine query layer as
metadata for gameplay/material consumers; this slice does not add physical surface response logic.

## Constraints and debug data

`createFixedJoint(firstEntity, secondEntity)` creates a runtime-only fixed joint between two valid
scene bodies. It rejects missing, zero, or identical endpoints. `bodyPosition` exposes a copied
engine-space position for diagnostics and deterministic tests, not a mutable Jolt handle.

`exportDebugDraw()` returns collider shape descriptors and generated box wire lines. It performs no
rendering and does not expose Jolt debug-render interfaces. Capsule/sphere shapes are represented by
their descriptors for a later viewer; renderer/editor integration is deferred.

## Conventions and limits

World units are meters, right-handed coordinates with +Y up, Euler angles in radians in X-then-Y-then-Z
composition. Simulation remains synchronous and single-threaded at the existing fixed step. The first
production slice does not replace the current player mover, provide asynchronous stepping/profiling,
persist joints, or add editor authoring/debug visualization. ADR 0027 records the proposed layer,
format-compatibility and runtime-joint choices.
