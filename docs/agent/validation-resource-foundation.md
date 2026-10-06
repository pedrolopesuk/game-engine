# M4.1 Resource / Content Foundation validation — 2026-10-06

## Implemented contract

- Project-scoped IDs use resource kind plus normalized relative path (`image://...`, `mesh://...`).
  Scene v6 serialization remains project-relative paths, so IDs reconstruct after scene/project reload.
- M3 content-addressed importers remain intact. Reimporting identical source bytes reuses the same
  path/ID; changed bytes produce a new immutable imported ID, while existing scene references keep
  resolving to their prior imported resource.
- The versioned `.fps-resource-index` persists one or more `project://`/linked-alias `source://`
  provenance references and imported resource dependencies without storing absolute paths. The
  Content Drawer hides this internal file. Linked-source paths remain in editor preferences.
- `ResourceManager` reports Missing/Loading/Ready/Failed states, transitions, revisions and
  operation-specific diagnostics. Image/mesh CPU snapshots are immutable shared ownership; the
  project-local cache is bounded to 256 MiB and 512 resident entries, with explicit Unload/Reload.
- File size/write-time changes trigger synchronous reload; explicit Reload forces a read if source
  tools preserve both metadata values. Static glTF external buffer files are revision dependencies.
- The renderer uses manager snapshots and revisioned GPU caches. It reloads GPU resources before frame
  command recording, waits for in-flight use before replacing them, and skips/logs only an actor with
  missing/failed resources. Project-root switches clear the prior GPU cache.
- Content Drawer project image/mesh details surface stable ID, origin/provenance, state and diagnostic;
  Reload Resource uses the same manager. Existing config/scene validation and linked-folder import stay
  on their existing M3 loader paths.

## Test coverage

`resources.lifecycle` exercises ID normalization/restart stability, Missing/Loading/Ready/Failed
transitions, failed import and repair, repeated cache reuse, immutable snapshots, explicit/automatic
reload, unload, content-addressed reimport, root escape and symlink rejection, external glTF buffer
invalidation, active/imported dependency invalidation and recovery, persistent provenance/dependencies,
and scene reference reconstruction. `editor.assets` validates project resources through the manager,
preserves existing M3 importer behavior, and verifies a deleted previously loaded file reappears as
Missing under the same ID. `integration.renderer` verifies in-place image modification reuploads the
GPU texture at the new revision and a missing scene texture omits its actor without validation errors.

## Verification

| Check | Result |
| --- | --- |
| `scripts\build.cmd windows-debug --gpu-tests` | Pass; CTest 13/13 |
| `scripts\build.cmd windows-release --gpu-tests` | Pass; CTest 13/13 |
| Native editor GUI, Debug | 9/9: Viewport, EditorTools, PlayTuning, Hierarchy, AssetBrowser, UnsavedChanges, InspectorHistory, ProjectWorkflow, Layout |
| Native editor GUI, Release | 9/9 (same modes) |
| Content Drawer Reload Resource | Debug/Release native AssetBrowser mode passed; stable ID returned Ready at revised CPU revision |
| Resource identity/state visual inspection | Captured project asset details show `image://checker.bmp`, Image, and Ready |
| `python scripts/check-format.py` (clang-format 20.1.8) | Pass |
| `git diff --check` | Pass |

GPU checks used the local Windows/Vulkan reference machine with Khronos core and synchronization
validation. The texture revision reload and missing-resource rendering cases completed with zero
Vulkan validation/synchronization messages.

## Intentional limits

- ResourceManager currently owns Image and static Mesh CPU resources. Scene documents and player/weapon
  configs retain their existing versioned loaders; this does not create a generic config/material API.
- The executable-relative M1 checker remains the renderer's immutable device-startup fallback; the
  manager handles project-assigned source/imported resources.
- IDs are stable within a project-manager scope, not globally unique across unrelated projects.
- Content-addressed imports are immutable versions; changed source content does not silently rewrite
  scene references. An explicit edit selects a newly imported ID.
- Revision polling uses file size and modification time; explicit Reload covers tools that preserve both.
- Loading is synchronous on the main thread. The dependency model covers glTF external buffers,
  imported mesh/material-image provenance, and active scene mesh/texture pairs, not arbitrary graphs or
  asynchronous streaming.
- Linked source aliases identify importer provenance; the linked folder's absolute path remains in
  per-user editor preferences and is not a portable runtime reference.
- External linked sources are not continuously watched or automatically recooked. Refresh and
  explicit reimport produce a new content-addressed ID when the source changes; old scene references
  remain valid to the prior imported version until explicitly updated.
