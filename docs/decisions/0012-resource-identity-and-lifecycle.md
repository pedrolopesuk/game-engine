# ADR 0012: Project-scoped resource identity and reload lifecycle

- Date: 2026-10-06
- Status: Implemented for M4.1 image and static-mesh consumers
- Owner: FPS Engine project

## Context

M3 had working image/mesh importers, content-addressed project imports, project-relative Scene
references, and renderer-owned GPU caches. It did not provide one engine-owned resource identity,
state, dependency, or reload contract. Repeated renderer requests used root/path keys, and changing
an imported file in place could leave the GPU cache stale. The M4 content/editor/gameplay systems
need stable references without exposing pointers or absolute developer paths.

## Decision

`ResourceManager` is a synchronous, project-scoped engine resource service for the current image and
static-mesh consumers. A stable `ResourceId` consists of kind plus normalized project-relative path;
the manager's canonical project root supplies scope but is never embedded in the ID. Scene documents
keep their existing project-relative image/mesh paths, and the same IDs are reconstructed after scene
reload, application restart, or project relocation. M4.1 does not add a project GUID/database or scene
format bump.

Existing importers remain the source-to-runtime pipeline. Project source resources retain their
project-relative source path. `.fpsmesh` and content-addressed imported images under `imports/` are
imported/runtime resources. Reimporting identical content reuses the existing path/ID; changed
content yields a new immutable imported ID. Existing scenes keep resolving to the prior import until
explicitly updated. A versioned `.fps-resource-index` records one or more relative source provenance
URIs and imported dependencies; linked folder paths remain in user editor preferences, never in
project/scene identity.

Resource states are Missing, Loading, Ready, and Failed. The manager owns immutable shared snapshots
of Image/Mesh CPU data; views retained by callers survive reload/unload safely. It uses a bounded
project-local cache (256 MiB, 512 resident resources), explicit unload/reload, and file size/write-time
checks for automatic invalidation. Explicit Reload handles edits that preserve both metadata values.
The renderer consumes manager snapshots, keys its separate bounded GPU cache by the same stable ID,
and replaces GPU resources by revision before recording frame commands.

Dependencies include static glTF external buffer files, imported mesh/material-image provenance, and
the active scene's mesh/image material assignments. They are normalized, observable, invalidation
aware, and cycle-checked. Active scene dependencies are rebuilt after scene/project changes; imported
provenance/dependencies survive application restart in the project-local index. There is no general
material graph, external service, database, asynchronous streamer, or asset-cooking pipeline.

## Alternatives and consequences

- **Absolute paths as IDs** were rejected because project relocation and packaging would invalidate
  references and leak machine-specific paths.
- **Content hashes as the sole ResourceId** were rejected because reimporting changed source bytes
  would change identity. Content-addressed imported paths remain immutable versions; the ID is kind
  plus the serialized relative path.
- **A global asset database** was rejected because the current project-local resource set can
  reconstruct identities and persist only its small provenance/dependency index.
- **Raw pointers into cache entries** were rejected because reload/eviction would dangle users.
  Shared immutable snapshots preserve outstanding reads while future lookups observe a new revision.
- Synchronous loading fits current editor/runtime consumers. File metadata polling and explicit Reload
  provide invalidation without committing to a background scheduler or streaming policy.
- The M1 executable-relative checker remains an immutable renderer startup fallback rather than a
  scene/project resource handle; mutable project-assigned images and meshes use this manager.

## Verification

`resources.lifecycle` covers stable IDs across manager restart, path normalization/confinement,
Missing/Loading/Ready/Failed transitions, cache reuse, immutable snapshots, modification/reload,
failed-import repair, unload, content-addressed reimport, external glTF buffer invalidation, material
dependency invalidation/recovery, persisted provenance/dependencies, and Scene reference
reconstruction. `editor.assets` exercises the existing M3 importer and Content Drawer path through
the shared manager. `integration.renderer` modifies an imported image in place and verifies GPU image
reupload at the new revision under Vulkan validation.
