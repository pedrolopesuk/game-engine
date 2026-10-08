# ADR 0032: HDR scene color and final-image post-process controls

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: issue #28 "Post-process stack & anti-aliasing" (first slice); builds on ADR 0031

## Context

ADR 0031 introduced an offscreen scene color and a frame-graph-driven composite pass. The scene
target used the 8-bit sRGB swapchain format, so lighting above 1.0 was clipped before any
exposure or tonemapping could run.

## Decision

- The scene color uses `VK_FORMAT_R16G16B16A16_SFLOAT` when the GPU supports it as a color
  attachment with blending and as a sampled image; otherwise it falls back to the swapchain format
  (logged once as `scene-color-format=swapchain-ldr`). `RendererStats::hdrSceneColor` reports it.
- `PostProcessSettings` (exposure, tonemapper None/Reinhard/ACES-fitted, contrast, saturation,
  vignette, plus the later FXAA toggle) lives in the graphics-API-free renderer core
  (`post-process.hpp`, in `fps_frame_graph`)
  with `validatePostProcess` (finite, documented ranges) and a CPU reference `applyPostProcess`.
- `Renderer::setPostProcess` validates before applying; invalid input leaves the active settings.
- The composite fragment shader applies the color-grade steps through push constants. Identity color
  operations are skipped by branches; `None` clamps to [0, 1], matching the old 8-bit target. ADR
  0043 enables FXAA by default, so edge pixels may change even when color-grade controls are at
  identity.
- ACES uses Krzysztof Narkowicz's published curve fit (a public formula, implemented independently).

## Alternatives considered

- **Keep an LDR scene target** - no headroom for exposure, bloom or tonemapping.
- **R11G11B10 float** - half the bandwidth, but no alpha and less precision; revisit once
  performance budgets are measured.
- **Uniform buffer for settings** - unnecessary for 32 bytes; push constants avoid per-frame buffers.

## Verification

- `renderer.post-process` unit test pins identity, tonemapper curves, exposure/saturation/contrast
  and invalid-setting rejection against the CPU reference.
- Strict Debug/Release `--gpu-tests` render a graded frame (ACES, exposure, contrast, saturation,
  vignette) with zero validation/synchronization warnings and verify invalid settings are rejected.
- The renderer visual capture with default settings reports the same reference colors as before
  (center RGB 191,98,98).

## Remaining for issue #28

Bloom, TAA/AA, ambient occlusion, SSR, motion blur, depth of field, color-grading LUTs,
post-process volumes and editor UI for these settings, auto-exposure.
