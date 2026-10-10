# Game Object composition (M4.2)

## Vocabulary and ownership

- `GameObjectBlueprint` is reusable authored defaults stored as a project resource.
- A component is one explicit, strongly typed capability/data record. The closed set currently
  includes `MeshComponent`, `ColliderComponent`, `WeaponComponent`, `AnimationComponent`,
  `AudioEmitterComponent`, `ScriptComponent`, `CharacterComponent`, `CameraComponent`, and
  `MovementComponent`.
- `Entity` remains a scene-local identity. A Blueprint-backed entity stores its resource path and
  sparse typed overrides; its hierarchy and `Transform` remain instance state, not Blueprint data.
- `Scene` owns entities and serializes their Blueprint references/overrides.
- Gameplay systems own behavior. `Combat` consumes `WeaponComponent`; the Blueprint/composition
  layer does not execute firing, damage, movement or interaction.

The engine retains a closed C++ variant and typed component structs. `engine/scene/property-reflection`
registers the supported component types with typed member accessors and descriptors for serialized
name, value kind, category, numeric range and enum values. It is an engine-owned reflection layer over
the declared fields, not an arbitrary property bag or replacement ECS. The runtime descriptors and
codecs contain no editor toolkit types; editor controls can add presentation metadata separately.
Component-level resource/path and cross-field constraints remain explicit validation rules.

The versioned `.fpsobj` reader/writer enumerates descriptors for field parsing, generic type/range/enum
validation and serialization. Version 8 adds Character, Camera and Movement component records; v1-v7
migrate in memory without changing their composition. It preserves field order, names, quoting and shortest
round-trip float spelling so checked-in version-1 assets remain byte-identical after load/save. Unknown
component names and unknown property names fail with actionable diagnostics. Game-object component
Inspector controls enumerate Weapon fields from the same descriptors; mesh, collider, animation,
audio and script-specific UI remains customized while their existing workflows continue to work. Bot settings
remain in `bot.cfg` and are not a GameObject component in this slice.

## Resource identity and resolution

`.fpsobj` documents have a versioned `fps-game-object` header. ResourceManager identifies them with
the project-scoped `gameobject://<normalized-relative-path>` ID and owns bounded source snapshots,
revision, lifecycle and diagnostics alongside image/mesh resources. Parsing and component validation
stay in `engine/scene`; malformed documents and unavailable component resources are reported against
the same ResourceManager ID as Failed. Stable ResourceIds and the existing dependency index record
Blueprint-to-mesh/image/audio and graph-resource edges. Component resource paths remain relative to the
project asset root. `.fpsgraph` and `.fpanim` use ResourceManager graph source snapshots and stable IDs.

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
- `AnimationComponent`: existing clip playback fields plus optional project-relative `.fpanim`; graph
  playback supersedes the clip when assigned.
- `ScriptComponent`: required project-relative `.fpsgraph`; execution state remains runtime-only.
- `CharacterComponent`: `.fpschar` reference and capsule radius/height used by the physics character.
- `CameraComponent`: first-/third-person, top-down or orbit mode with view/arm tuning.
- `MovementComponent`: `.fpsmove` tuning reference plus Walk/Fall/Fly/Swim mode.

The version-1 `weapon.cfg` reader remains only as migration compatibility and returns the same typed
`WeaponComponent`. The sandbox and editor Play path load `test-rifle.fpsobj` through ResourceManager.
The Character/Camera/Movement components are consumed by the generic Gameplay Framework (ADR 0057);
the `WeaponComponent` remains FPS-specific behavior backed by the shared composition/asset model.
No door, pickup or vehicle component is implied by this closed set.

## M4.3 editor authoring workflow

The existing editor owns a typed `BlueprintDocument` while editing; this is UI document state, not a
parallel runtime resource model. The Content Drawer creates and opens `.fpsobj` files, and save uses
`saveGameObjectBlueprint` followed by ResourceManager reload/resolution. The Blueprint Inspector edits
only the closed Mesh/Collider/Weapon variant alternatives. Adding/removing one of these is safe because
the vector is validated for duplicate component types and the Blueprint document history stores typed
snapshots; no reflection, property bags or component registry are involved.

Instantiating from the Content Drawer creates one regular Scene entity with its own stable ID,
Transform, `.fpsobj` resource path and sparse supported overrides. Rendering and Play resolve that
reference against ResourceManager, so reloading changed Blueprint defaults updates inherited values;
scene-authored optional WeaponComponent override values remain applied. Scene v7 serialization remains
unchanged. Blueprint and Scene dirty baselines/history are independent; Blueprint replacement/close
uses Save / Discard / Cancel. Play continues to resolve into a runtime Scene copy.

The initial Inspector exposes typed Mesh resource paths/material, Collider fields, Weapon defaults,
and only the existing sparse Weapon override fields. Weapon default fields enumerate from descriptors;
the existing sparse Weapon override path remains explicit. A resource path is entered as a
project-relative path and validated through ResourceManager on save/resolve. No multi-entity or nested
Blueprint inheritance model is added in this slice.

## R2 property reflection first vertical slice

ADR 0019 records the proposed constexpr descriptor approach and alternatives. `MeshComponent`,
`ColliderComponent`, `WeaponComponent`, `AnimationComponent` and `AudioEmitterComponent` are all
registered. Descriptor-based `setProperty` enforces declared ranges/enums, and `.fpsobj` deserialization
uses the same metadata for generic validation. Versioning/migration histories, arbitrary user-defined
types, generic override serialization, and descriptor-driven controls for all component Inspector
fields remain future work. The ADR is **Proposed - needs human review**.

## M4.4 AnimationComponent

The closed component set adds typed `AnimationComponent { clip, playbackSpeed, loop }`. It selects one
named clip on the same Blueprint's skeletal `MeshComponent`; ResourceManager resolution verifies the
mesh is skeletal and the clip exists. The component stores no current time or playback state. Scene
instances continue to serialize the Blueprint reference only. `AnimationSystem` owns runtime time by
stable Scene entity ID, and editor/sandbox Play/Pause/Stop controls its transient state. Blueprint
Inspector lists the mesh's joint/clip metadata and offers clip or graph selection; the instance Inspector
shows inherited settings read-only. Graph playback validates against the mesh and drives existing CPU
deformation. Clip-only assets remain unchanged.

## Graph behavior lifecycle (ADR 0035)

`GameplayGraphRuntime` is the engine-owned owner shared by editor Play and sandbox. It creates transient
per-entity VM instances from resolved ScriptComponents, fires `OnBegin`, fixed-step `OnTick`, and
Combat-targeted `OnHit(damage)`, and surfaces compile/execution diagnostics. Active instances retain
their compiled snapshot until Stop; graph edits are observed on the next Play. No VM state is serialized
in `.fps` or `.fpsobj`.

## M4.5 AudioEmitterComponent

The closed component set adds `AudioEmitterComponent { audioResource, gain, loop, minimumDistance,
maximumDistance }`. The resource is a project-relative WAV loaded through ResourceManager; Blueprint
resolution records a game-object-to-audio dependency and fails with the underlying resource diagnostic
if it is unavailable. These fields are authored defaults. Runtime playback state is not serialized:
the application/editor Play layer keys emitter handles by stable Scene entity ID and uses the
instance's resolved world position. Pause/Stop control transient handles. There is no generic audio
property map or per-frame state in Blueprint/Scene documents.
