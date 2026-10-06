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

The renderer decodes the cooked/project BMP through the existing confined image loader, uploads one
sRGB sampled image, allocates a descriptor from the bounded material pool and caches it by relative
asset path. Per-entity draws bind the relevant descriptor; actor tint and tiling continue through
the shared material/shader interface. Cached imported textures are capped at 128 entries/256 MiB.
No graphics-library types enter scene/resource public data. This is a scene-assigned single image
material, not a general material graph. A limited shared glTF base-color factor/external image may be
imported with geometry, subject to ADR 0010 restrictions.

## Alternatives and consequences

- Keeping absolute references to linked images breaks scenes after folder unlink/move. Copying into
  project assets preserves portable scene files at the cost of generated asset storage.
- Treating an image tile as actor tint or marking a reference without sampling it would not be a real
  texture assignment. The renderer receives a separate GPU image/descriptor and actual draw binding.
- A generalized material/texture registry is broader than this first consumer. Current renderer cache
  is path-keyed, in-memory and synchronous; packaged projects must include `assets/imports`.
- Mipmaps, material graphs, normal maps, embedded/multiple glTF images/materials and live hot reload
  remain later work. Unsupported formats/features produce explicit validation/import failures.

## Verification

`editor.assets` verifies BMP/PNG decoding, content-address import/deduplication and portable references;
`core.scene` covers scene-v6 texture round-trip and path confinement. Strict renderer integration
assigns cooked BMP/PNG images to imported geometry and verifies actual upload/material bindings while requiring
zero Vulkan validation/synchronization messages. Native Debug/Release drag a BMP onto the linked GLTF
actor, verify source-to-project import and entity assignment in logs/Details, and inspect the textured
viewport capture. Full results: `docs/agent/validation-editor-m3.md`.
