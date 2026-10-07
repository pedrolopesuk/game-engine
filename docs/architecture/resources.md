# Resource and asset lifecycle (M4.1)

Data tables are also project resources: `ResourceKind::DataTable` uses `table://` IDs and the same
ResourceManager lifecycle. The first closed typed schema, `.fpstable` `BotTuning`, is described in
`gameplay-data.md` and ADR 0025.

## Scope and ownership

`engine/resources/ResourceManager` is the project-scoped engine CPU resource cache used by the
renderer and the Content Drawer. It owns real `Image` and `Mesh` load/reload
consumers. Importers in `image.cpp` and `mesh.cpp` continue to validate source formats and produce
engine-owned values; linked folders remain explicit editor import sources. Renderer GPU images,
descriptors and buffers remain renderer-owned and are a separate revisioned cache.

Loading is synchronous and single-main-thread in M4.1. Do not call the manager concurrently. This
keeps the existing M3 startup/drop behavior and leaves asynchronous work for later without adding a
threading contract prematurely.

## Identity and source/imported distinction

An ID is the resource kind plus a normalized project-relative asset path, such as
`image://imports/texture-<hash>.png` or `mesh://imports/model-<hash>.fpsmesh`. An ID is scoped to the
manager/project root. The absolute root is context used for path validation, never the serialized
ID. Scene v6 already stores project-relative mesh/texture paths; reopening a scene/project or creating
a new manager reconstructs the same IDs without a scene format bump.

Project files outside `imports/` are project source resources. Content-addressed outputs under
`imports/` are imported/runtime resources. The `.fps-resource-index` sidecar (version 1) records one
or more `project://` or linked-alias `source://` provenance references for an imported ID and
persistent importer dependency edges. It stores no absolute linked-folder paths. Those remain in
existing editor preferences. `AssetBrowser` hides the internal index file.

The existing image/mesh importers remain authoritative. Reimporting identical source bytes reuses the
existing content-addressed path and ID. Changed bytes generate a new imported ID; the old imported
file and references remain valid until a scene explicitly changes to the new ID. Project source
resources instead retain their path ID and advance revision on reload.

## States and diagnostics

```text
Missing ──request/retry──> Loading ──success──> Ready
                              └──failure──> Failed
Ready ──source changed / Reload──> Loading
Ready ──Unload / cache eviction──> Missing (diagnostic distinguishes not-resident from absent file)
Failed/Missing ──explicit retry or changed source──> Loading
```

Each `ResourceInfo` reports kind/ID, origin, state, monotonically increasing successful-load revision,
resident bytes, source provenance, source-file dependencies, resource dependencies, and the last
diagnostic (`code`, operation, reason, next action). A bounded state-transition history makes the
synchronous Loading transition observable in tests/tools. Unsupported formats, path escapes, missing
files, malformed data and missing dependencies never return Ready.

## Cache, snapshots and reload

Repeated requests for the same ID reuse one immutable CPU cache value and revision. The manager cache
is bounded at 256 MiB and 512 resident resources; it evicts least-recently-used manager ownership,
while outstanding `shared_ptr<const T>` snapshots remain valid. Handles contain stable IDs, not data
pointers. Reload replaces the cache's snapshot; existing views remain safe and new requests see the
new revision. Explicit Unload drops manager ownership and allows a later request to load again.

Request/Refresh checks file size and modification time. Changed stamps trigger Loading/reimport and
successful revision increment. Explicit Reload forces an importer read if an external tool preserved
both size and timestamp. Failed/Missing results are cached for an unchanged stamp and can be retried
explicitly or when the stamp changes.

The renderer obtains CPU snapshots through the manager and tracks the resource revision in its GPU
cache. It prepares/replaces changed GPU resources before recording frame commands, waits for in-flight
use before destruction, and reports failures without drawing fake/default content for the affected
actor. Project-root switches clear the old root's GPU caches and manager records.

## Dependencies

Two current dependency forms are represented:

1. Imported-model provenance/dependency: a mesh import that supplies an external glTF base-color
   image registers mesh → image in `.fps-resource-index`.
2. Active scene material dependency: an entity that references a mesh and texture registers mesh →
   image while the renderer consumes the loaded scene. These active edges are rebuilt after scene or
   project load, so obsolete assignments do not persist as active dependencies.

Static glTF `Mesh` values also expose project-relative external buffer files. Their file stamps take
part in mesh reload detection. Dependency edges are deduplicated and cycle-checked. When a dependency
revision changes or becomes unavailable, dependent records reload and either become Ready or Failed
with a dependency diagnostic.

## Path and error policy

IDs normalize separators and redundant path components. Absolute/rooted and escaping paths are
rejected; on Windows IDs case-fold ASCII path text while filesystem resolution remains root-confined
through canonical paths and symlink checks. Project references never contain absolute paths. Linked
source paths are accepted only by the existing explicit importer boundary and are cooked into
project-owned resources before a scene references them.

## M4.1 limits

- The manager currently owns Image and static Mesh runtime types; project scenes and player/weapon
  configuration retain their existing versioned loaders.
- The M1 executable-relative checker remains the renderer's immutable device-startup fallback; it is
  not a project-assigned resource handle. Project source/imported images and scene mesh resources use
  ResourceManager.
- Dependency graph inputs are importer metadata and active mesh/texture assignments, not a general
  material graph.
- Import remains synchronous; no background streaming, file watcher, or full cooking pipeline is
  introduced.
- Revision detection uses file size and write time unless an explicit Reload is requested.
- Content-addressed imports are immutable versions; changing a source does not silently rewrite
  existing scene references.
- Project-root resources and their current glTF buffer/material dependencies are revision-checked.
  External linked-source folders are not watched automatically; Refresh/reimport uses the existing
  importer, records the new source provenance, and leaves old content-addressed references intact.

## M4.2 game-object resource extension

The existing manager now also caches bounded `.fpsobj` source snapshots under
`gameobject://<normalized-relative-path>`. It retains the same project scope, stable ID, lifecycle,
revision, cache bounds, reload and diagnostic contract. `engine/scene::GameObjectBlueprint` parses
the snapshot into closed, typed components and reports malformed documents or invalid referenced
resources back to the manager's Failed state. Blueprint-to-image/mesh edges use the same persisted
resource dependency index; there is no parallel Blueprint registry or asset cache. See
`docs/architecture/game-object-composition.md` for the component/instance boundary.

## M4.4 skeletal mesh extension

`ResourceKind::Mesh` remains the only mesh identity. `.fpsmesh` v1 static files remain readable;
version 2 appends bounded typed skeleton joints, parent indices, inverse bind matrices, four
per-vertex joint influences, and named animation clips/channels. ResourceManager snapshots continue
to own one immutable `Mesh` value and count geometry, skin, hierarchy and clip data toward the existing
cache bound. The private cgltf importer supports one active skinned mesh node/skin per asset, retained
joint ancestors, `JOINTS_0`/`WEIGHTS_0`, and LINEAR/STEP translation/rotation/scale tracks. Unsupported
extensions, additional influence sets, cubic-spline/morph animation, and mixed/multiple skinned mesh
nodes fail explicitly. GPU skinning is deferred.

## M4.5 audio extension

`ResourceKind::Audio` identifies project-relative `.wav` files as `audio://` resources. Its immutable
`AudioClip` stores PCM16 mono frames, sample rate, channel/frame metadata and duration derived from the
decoded frame count. ResourceManager owns cache bytes, snapshots, lifecycle/reload and diagnostics
under its existing project-root and cache bounds. The importer accepts bounded uncompressed RIFF/WAVE
PCM16 mono only (16 MiB source, 30 seconds, 8–192 kHz); it rejects malformed or unsupported data
instead of adapting or truncating it. AudioEmitter Blueprint dependencies use the existing resource
index. No compressed format or streaming resource category is introduced. See
`docs/architecture/audio.md` and ADR 0015.

## M4.6 navigation extension

`ResourceKind::Navigation` identifies versioned `.fpsnav` data as `nav://` resources. Its bounded,
little-endian payload contains a Recast/Detour 1.6.0 generator version, one serialized Detour tile,
bake settings, a deterministic source signature and engine-owned debug triangles. ResourceManager
provides the same project confinement, stable snapshots, cache accounting, revision/reload and
diagnostics as other CPU resources. The signature covers resolved supported static collider geometry
and bake settings; editor comparison labels loaded data Stale without making the resource unreadable.
See `docs/architecture/navigation.md` and ADR 0016.
