# ADR 0010: Static glTF/GLB import and project-owned cooked meshes

- Date: 2026-10-05
- Status: Implemented first static-mesh/editor placement slice
- Owner: Project owner; implemented through the coding-agent workflow

## Context

The Content Drawer should browse linked source folders without making saved scenes depend on absolute
source paths. Dropping a model into the viewport must create actual scene geometry and a usable actor.
The renderer consumes engine-owned TRS and indexed vertices; scene documents use stable entity ids.

## Decision

Admit **cgltf 1.15**, MIT, pinned to dereferenced commit
`360db1a95480fe102ae9c69b27c5d101167ff5ba`. Compile one private implementation TU; no upstream
CMake/tests/samples execute. The importer supports bounded GLB or glTF with root-confined local
buffers, validates cgltf data, bakes active-scene node transforms, requires static triangle
primitives, generates flat normals, preserves UV0, centers geometry and normalizes its bounds.
It rejects invalid/oversized files, external/encoded data URIs, sparse/compressed accessors,
Draco/meshopt, non-triangles, morph targets, skins, animation, required extensions and missing
geometry. GLB BIN chunks and external relative buffer files are supported.

Imported geometry is content-address cooked to `assets/imports/model-<FNV64>.fpsmesh`, a versioned
engine-owned bounded format. The Outliner/scene stores the project-relative cooked path, never the
linked source location. M4.1's `ResourceManager` loads this validated format into a stable
project-scoped CPU resource; the renderer uploads its revision into cached GPU vertex/index buffers.
Selection uses a reversed-index hull for thin/open triangle surfaces. Limits are 32 MiB per source
file/buffer and aggregate input, 300k vertices, 900k indices, 64 MiB per GPU mesh and 256 MiB total
GPU cache. Each actor currently uses its oriented bounding-box collider. Model import also recognizes
one shared opaque glTF base-color material: a factor and optional external, root-confined BMP/PNG/JPEG
image are cooked through the existing image importer and attached to the placed actor. Embedded images,
multiple primitive materials, texture transforms, non-default metallic/roughness and advanced maps fail
explicitly; rendering uses the existing tint-times-sRGB-texture material path.

The Sources tree accepts user-chosen linked folders; paths are stored in editor preferences, separate
from project/scene documents. Import cooks geometry into the project so unlinking a source never
breaks a scene actor. Actor drop uses a ray-box nearest-surface hit and offsets by the projected half
extent. The asset browser validates through the same importer before drag is accepted.

## Alternatives and consequences

- Hand-parsing glTF duplicates a large format/validation surface; a broad asset framework adds more
  dependency and runtime boundary than this static-mesh slice needs. cgltf is small, MIT and has no
  transitive dependencies; its embedded JSMN notice is retained in fetched source.
- Storing source absolute paths would make scene files machine-specific. Cooking creates a portable
  project-owned reference, at the cost of generated disk space and synchronous one-time import.
- Rendering the built-in cube in place of source geometry would only simulate a model import. Real
  indexed GPU buffers and strict-validation render coverage are included to avoid that fake path.
- Multiple/advanced materials, embedded images, animations, skinning, exact triangle collision, and
  automatic recooking when an external linked source changes are deliberately not claimed. M4.1 can
  reload a changed project-root resource revision; it does not discover/reimport changed linked-source
  files. The current collider is the model bounds box.

## Verification

`editor.assets` creates original glTF and GLB triangle fixtures and checks geometry, bounds, URI
confinement, malformed input, content-hash reimport and cooked reload. Scene tests cover v5 path
serialization/rejection. `integration.renderer` draws an imported cooked model and its selection hull,
asserts indexed draw counts and requires zero Vulkan validation/synchronization warnings/errors.
Native Debug/Release checks link an isolated source folder and drag its GLTF onto the viewport; the
saved actor gets a project-relative cooked reference and is visible/selectable.
