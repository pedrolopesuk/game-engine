# 0006 — M1 original texture and shared material

- **Status:** implemented, locally validated
- **Date:** 2026-10-04
- **Owner:** project owner; coding agent implements the approved next M1 texture/material slice

## Context

Mesh/camera rendering is owner-confirmed. M1 requires a simple material/texture before the M2
physics slice. There is no general asset system or editor yet; the consumer is the existing scene.

## Decision

Author version-1 checker JSON and a deterministic BMP build generator. Reuse pinned SDL's maintained
BMP decoder behind `fps_resources::loadBitmap`, returning owned RGBA8 bytes. Restrict inputs to
project-root-contained, bounded, uncompressed 24/32-bit BMP; fail before rendering if import fails.

Upload one immutable device-local sRGB texture using a startup staging buffer and explicit
transfer/fragment barriers. Keep one sampler and combined-image descriptor shared across the scene.
UVs and 96-byte MVP/tint/tiling push data have actual shader consumers. Texture/material lifetime
is device-wide, independent of swapchain resize. Free staging after a completion fence, and retain
partial-init ownership for failure unwinding. Keep both asset/shader folders beside the EXE.

## Alternatives and consequences

An additional PNG/JPEG decoder is unnecessary for this original M1 asset; admitting one now adds
source/license/build costs without a needed consumer. A custom pixel decoder would duplicate SDL.
Procedural pixels generated only inside the renderer would not prove real file decoding and missing/
corrupt asset handling. Full asset registries, reload and material editors are later consumers.

Python is now a build-time requirement even with `BUILD_TESTING=OFF`; it was already documented
for development/tests. The generated BMP is portable standard output, not serialized C++ memory.
Nearest sampling/one mip/opaque tint is deliberate initial scope; distant aliasing and lack of alpha
blending/PBR remain limitations. No new runtime provider/network or dependency-pin change occurs.

## Validation

See `docs/agent/validation-material-texture.md`: both builds pass 8/8 CTest suites, actual screenshot
contrast/depth inspection and native control checks pass, and Vulkan core/synchronization is clean.
