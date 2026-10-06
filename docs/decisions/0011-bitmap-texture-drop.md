# ADR 0011: Project-owned image assignment from the Content Drawer

- Date: 2026-10-05
- Status: Implemented first texture-assignment slice
- Owner: Project owner; implemented through the coding-agent workflow

## Context

The model workflow already links user-selected source folders and cooks static geometry into project
assets. Textures dragged into a scene also need a portable reference and an actual GPU material
consumer; otherwise a successful UI action would be a fake assignment. The current image boundary
accepts bounded BMP/PNG/JPEG into owned sRGB RGBA8, and the renderer uses one shared sampled texture
descriptor/material pipeline. BMP reuses SDL; pinned private stb_image decodes PNG/JPEG.

## Decision

The editor accepts BMP/PNG/JPEG drops onto the nearest visible mesh actor under the pointer. It validates and
copies source bytes to a content-addressed `assets/imports/texture-<FNV64>.<ext>`; no linked-source
absolute path is written to the scene. The actor's `textureAsset` stores this project-relative image
path in **scene v6**. Older v1–v5 scenes migrate with an empty reference (the existing checker default).
Drop assignment commits to scene Undo/Redo.

The renderer consumes an engine-owned `ResourceManager` image snapshot, uploads one sRGB sampled
image, allocates a descriptor from the bounded material pool and caches the GPU entry by stable
resource ID and revision. Per-entity draws bind the relevant descriptor; actor tint and tiling continue
through the shared material/shader interface. Cached imported textures are capped at 128 entries/256
MiB. M4.1 replaces the M3 path-only cache lookup with revision-aware reload while preserving the
renderer's private GPU ownership. No graphics-library types enter scene/resource public data. This is
a scene-assigned single image material, not a general material graph. A limited shared glTF base-color
factor/external image may be imported with geometry, subject to ADR 0010 restrictions.

## Alternatives and consequences

- Keeping absolute references to linked images breaks scenes after folder unlink/move. Copying into
  project assets preserves portable scene files at the cost of generated asset storage.
- Treating an image tile as actor tint or marking a reference without sampling it would not be a real
  texture assignment. The renderer receives a separate GPU image/descriptor and actual draw binding.
- A generalized material graph is broader than this consumer. The M4.1 resource index persists only
  source provenance/dependency edges needed by the current image/mesh path; packaged projects must
  include `assets/imports` and `.fps-resource-index`.
- Mipmaps, normal maps, embedded/multiple glTF images/materials, and automatic reimport of changed
  external linked-source files remain later work. Same-path project resource revisions reload; explicit
  reimport of changed linked content creates a new immutable ID. Unsupported formats/features produce
  explicit validation/import failures.

## Verification

`editor.assets` verifies BMP/PNG decoding, content-address import/deduplication and portable references;
`core.scene` covers scene-v6 texture round-trip and path confinement. Strict renderer integration
assigns cooked BMP/PNG images to imported geometry and verifies actual upload/material bindings while requiring
zero Vulkan validation/synchronization messages. Native Debug/Release drag a BMP onto the linked GLTF
actor, verify source-to-project import and entity assignment in logs/Details, and inspect the textured
viewport capture. Full results: `docs/agent/validation-editor-m3.md`.
