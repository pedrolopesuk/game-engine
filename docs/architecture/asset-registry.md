# Asset Registry and Content Browser (R2 issues #10/#11 first slices)

`resources::AssetRegistry` is a read-only inventory layer over a project asset root. It recognizes
image (BMP/PNG/JPEG), mesh (GLB/glTF/`.fpsmesh`), GameObject (`.fpsobj`), audio (WAV) and navigation
(`.fpsnav`) files. Each entry records a normalized project-relative path, file size/write time, kind,
ResourceManager stable ID and the last observed resource state. Existing ResourceManager identities
remain authoritative; the registry introduces no serialized ID or cache format.

`scan()` builds the in-memory inventory. `refresh(relativePath)` re-stats and upserts one supported
file, or removes its inventory row when the file no longer exists. Callers can pass a newly renamed
path to add it; old path identity is removed separately. This intentionally does not rewrite incoming
references or create redirectors. Operations are synchronous and callers own file-change detection.

Dependencies and referencers are projected from ResourceManager's existing cycle-checked graph.
Validation asks the manager to load each supported resource, resolves `.fpsobj` dependencies using
the existing GameObject resolver, checks dependency targets against the scan, and optionally invokes
a caller-provided naming rule. The `fps_validate_assets` command provides the first headless consumer;
the Content Drawer presents dependency/referencer lists for the selected resource.

The Content Drawer layers case-insensitive search (filename/path/kind/status and user tags), kind and
validation-state filters, and user collections over the inventory. Collections and per-asset tags are
stored in version-1 `.fps-editor-content` at the project root, outside `assets/`; unsupported future
versions fail without replacing the loaded state. These are editor metadata, not runtime resources.

`renameMove(from, to)` is confined to the project asset root, preserves the extension, refuses an
existing destination, and rewrites exact quoted path references in all `.fpsobj`, `.fps`, and
`.fpstable` files under the project. Rewritten documents are staged and structurally parsed before the
asset/reference files are replaced; synchronous write/rename failures restore backups. The operation
then rescans the registry. Existing ResourceManager referencer edges remain the source for the
Details-panel "Referenced By" action; the browser does not introduce another dependency graph.

This is a first slice: the in-memory inventory still recognizes only supported runtime kinds, and
collections/tags are editor-only. There are no redirectors, live watching, cooked registry data,
renderer/GPU thumbnails, previews, bulk operations, folder operations, or drag/drop enhancements.
Multi-file replacement is rollback-safe for reported synchronous errors but cannot guarantee
power-loss atomicity across separate filesystem entries.
