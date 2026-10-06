# Game Object composition (M4.2)

## Vocabulary and ownership

- `GameObjectBlueprint` is reusable authored defaults stored as a project resource.
- A component is one explicit, strongly typed capability/data record. The initial closed set is
  `MeshComponent`, `ColliderComponent` and `WeaponComponent`.
- `Entity` remains a scene-local identity. A Blueprint-backed entity stores its resource path and
  sparse typed overrides; its hierarchy and `Transform` remain instance state, not Blueprint data.
- `Scene` owns entities and serializes their Blueprint references/overrides.
- Gameplay systems own behavior. `Combat` consumes `WeaponComponent`; the Blueprint/composition
  layer does not execute firing, damage, movement or interaction.

The engine uses a closed C++ variant and explicit per-component schemas/codecs. Property names and
types are limited to declared component fields. This is composition metadata, not a reflection
system, arbitrary property bag or replacement ECS. Existing scene and runtime entity boundaries
remain in place.

## Resource identity and resolution

`.fpsobj` documents have a versioned `fps-game-object` header. ResourceManager identifies them with
the project-scoped `gameobject://<normalized-relative-path>` ID and owns bounded source snapshots,
revision, lifecycle and diagnostics alongside image/mesh resources. Parsing and component validation
stay in `engine/scene`; malformed documents and unavailable component resources are reported against
the same ResourceManager ID as Failed. Stable ResourceIds and the existing dependency index record
Blueprint-to-mesh/image edges. Component resource paths remain relative to the project asset root.

Runtime resolution reads the typed component list, validates it, validates referenced resources,
registers dependencies, then overlays instance overrides. The `Entity` identity, parent and
`Transform` are retained separately. For a Scene-backed instance, resolved mesh/collider values are
adapted onto a runtime `Entity` value consumed by the existing renderer/physics paths; WeaponComponent
remains in the resolved composition for Combat. An unsupported/missing component or invalid override
fails resolution with an actionable diagnostic.

The Scene v7 format adds an optional `.fpsobj` reference and sparse `WeaponComponent` overrides.
Scene versions 1–6 still load as legacy inline entities. Existing inline scene fields remain the
legacy representation; for a Blueprint-backed entity the Blueprint composition is the resolved
component source, while the entity retains its scene identity and placement.

## Initial component fields

- `MeshComponent`: project-relative static mesh/image references, tint and tiling.
- `ColliderComponent`: supported shape, motion, collision and query flags.
- `WeaponComponent`: stable weapon ID, display name, hitscan mode, damage, fire interval, magazine,
  reserve, reload duration and range.

The version-1 `weapon.cfg` reader remains only as migration compatibility and returns the same typed
`WeaponComponent`. The sandbox and editor Play path load `test-rifle.fpsobj` through ResourceManager.
Additional gameplay components are introduced with their actual runtime consumers; no door, pickup,
vehicle, bot or game-mode definition family is established in this slice.

## M4.2/M4.3 boundary

M4.2 supplies the asset/type model, serialization, validation, resource lifecycle/dependencies,
runtime composition, sparse runtime override persistence and a working data-driven weapon consumer.
It does not include a Blueprint editor, creation/authoring UX or broad instance-editing workflows;
those remain M4.3.
