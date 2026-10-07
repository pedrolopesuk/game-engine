# ADR 0027: Production physics first vertical slice

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: R7 issue #42, Production physics layer

## Context

The current `physics::World` owns Jolt and a fixed-step character, but gameplay calls a single
unfiltered raycast. Collider Blueprints have no engine material or explicit query-layer data, and
there is no constraint or engine-owned debug geometry export. Issue #42 names a broader production
physics capability; this slice adds the smallest useful wrapper APIs while preserving existing
player/combat/bot behavior and legacy asset loading.

## Decision

- Keep Jolt implementation types private in `engine/physics`. Add engine-owned query descriptors and
  results for raycast, sphere/capsule sweep and overlap, with 32-bit layer/mask matching and an
  optional ignored stable scene-entity id. Existing `World::raycast(origin, direction, distance)`
  remains a compatibility overload with its current default filtering behavior.
- Assign scene collider bodies a stable engine layer (default world layer; authored Blueprint
  colliders may choose another bit). Queries test `(bodyLayer & queryMask) != 0` and
  `(queryLayer & bodyMask) != 0`. Query-disabled bodies are excluded from query APIs while remaining
  available to physical collision according to the existing collision setting.
- Add friction, restitution, surface id, layer and mask to `ColliderComponent` using the existing
  property reflection descriptors. Defaults are Jolt's existing friction/restitution defaults,
  surface 0, world layer and all-layer mask. Append fields in `.fpsobj` v1 and default them when
  loading legacy records; do not change the format version. Runtime-only resolved collider metadata
  is not added to the `.fps` scene serialization layout.
- Provide a fixed-joint wrapper between two stable scene entity ids and a read-only body-position
  query so deterministic tests can validate constraint stability without exposing Jolt bodies.
- Export engine-owned collider shape and wire-line snapshots for later viewers. No renderer or
  editor integration is part of this issue slice.
- Sort overlap results by stable entity id then target id rather than expose Jolt broadphase order.
- Refactor Combat and Bot to use query descriptors while retaining their current layer mask and
  nearest-hit semantics.
- Defer character-mover replacement, async simulation, profiling, authored constraint assets/editor
  controls, multiple constraint families, ragdoll, destruction, vehicles and renderer integration.

## Alternatives considered

- Expose Jolt query/filter/constraint types: rejected because this would leak vendor types into
  gameplay and violate the established engine boundary.
- Add a generic collision-channel registry: deferred because bit fields on the current collider and
  query are sufficient for a real consumer and do not require a new asset/registration system.
- Version all scene files immediately for material persistence: deferred because the requested
  material authoring contract is on `.fpsobj` `ColliderComponent`; changing `.fps` is unnecessary.

## Consequences and remaining work

The query API is synchronous and main-thread-only, matching current World ownership. Layer ids are
single-bit masks and the initial body mapping is intentionally small. Materials affect Jolt body
friction/restitution; surface ids are metadata for future gameplay consumers. The fixed joint is
runtime-created only. Debug export is data-only and must be connected to a viewer in a later slice.
Character movement still uses `CharacterVirtual`; async stepping, performance instrumentation,
authored joint persistence and editor collision debugging remain open. Human review is requested for
the layer/mask semantics, legacy `.fpsobj` defaults, and runtime-only joint/debug-export policy.

## Verification plan

Focused physics tests cover ray filtering/ignore-entity, sphere and capsule sweeps, overlap, invalid
query inputs, physics material application/metadata, fixed-joint stability, and debug exports.
Blueprint tests cover reflected material/filter fields, range validation, round-trip serialization
and legacy v1 loading. Existing player, Combat and Bot tests remain green. Debug/Release CTest,
formatting and diff checks are required. Native viewer/manual verification is not applicable because
this slice exports data without rendering it.
