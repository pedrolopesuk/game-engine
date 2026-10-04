# ADR 0005 — Depth-tested primitive scene and preview camera

**Status:** implemented. **Date:** 2026-10-04. **Owner/approver:** project owner via Task 5 continuation.

## Decision

Use small engine-owned Camera/Vec3/Mat4 values with explicit RH/meter/+Y/-Z/radian/column-vector
conventions. Validate projection/clip data, map Vulkan depth to 0..1 and flip projection Y.
The app's variable-delta camera mover is a scene viewer, not an FPS player or physics substitute.

Upload one original indexed cube with per-face normals and reuse it for six transformed/tinted
draws. Add the real graphics pipeline and per-swapchain-image depth resources. Retain the existing
Vulkan synchronization/lifetime boundary; include prior late depth writes in render-pass dependencies.

Compile project-authored GLSL with installed `glslc`; SDK 1.3.296.0 is the reviewed/pinned developer
and CI baseline. Build-time shader compilation is now required, changing the earlier header-only
bootstrap build requirement. Runtime loads generated SPIR-V executable-relatively with bounds,
alignment/magic/read validation and actionable failures. It still needs no SDK/compiler/provider.

## Alternatives and consequences

Embedding hand-written/unchecked SPIR-V or silently using stale shader binaries would hide source
changes and errors. Adding a second downloaded shader compiler library would duplicate the already
installed SDK tooling. CI therefore installs the same pinned SDK rather than fetching latest tools.
Keep the `shaders` directory with the executable; no checked-in generated binaries are added.

Lighting is basic directional/ambient color, not PBR; object transforms are translation/positive
axis scaling only. The scene remains original primitives without external asset/license ambiguity.
Texture/material completion precedes M2 physics in milestone order.
