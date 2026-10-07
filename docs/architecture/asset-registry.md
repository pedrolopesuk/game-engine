# Asset Registry (R2 issue #10 first slice)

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

This slice does not index scene/project/config links, unsupported files, tags, folder metadata, or
external linked-source references. The inventory is not persisted or included in packaged runtime
payloads. Rename redirectors, continuous file watching, cooked registry data, generalized reference
fixup and Content Browser search are deferred.
