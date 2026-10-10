# ADR 0043: Scene lighting, sun shadows and image quality

- Date: 2026-10-08
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Scope: showcase/lighting first vertical slice
- Amended by: ADR 0053 (the single 2048 sun map is replaced by cascaded shadow maps; FXAA is
  limited by the Anti-Aliasing scalability group)

## Context

The renderer had a fixed vertex-color diffuse term, a flat clear color, no shadows, and no
anti-aliasing. The existing HDR scene target, composite/post-process stage, and graphics-API-free
frame graph provide the right path for an integrated lighting pass without changing gameplay or
resource ownership boundaries.

## Decision

- Scene format v12 adds an optional `world-light` record for the directional sun, linear sun color
  and intensity, shadow enablement, hemispheric sky/ground ambient, and horizon/zenith sky colors.
  Versioned-document migrations from v1-v11 remain in-memory; an omitted record resolves to the
  documented elevated warm sun and ambient/sky defaults. `world-post` appends an optional FXAA flag;
  legacy records default it on. Scene round-trip/migration tests pin both behaviors.
- The renderer uses one 2048 x 2048 directional depth map fitted to the bounds of visible scene
  meshes. A rotation-independent enclosing sphere, texel-snapped light-space center, Vulkan 0..1
  depth projection, raster slope bias, a world-normal receiver offset of 1.5 shadow texels, and 5 x 5
  percentage-closer filtering stabilize and soften shadows. Static and current CPU-skinned vertex
  buffers both submit to the depth-only pass and the forward scene shader samples it for receivers.
  The frame graph declares the depth write and depth-read dependency and records the image
  transitions.
- Scene shading uses linear albedo/tints, Lambert diffuse plus roughness-controlled Blinn-Phong
  highlights, hemispheric ambient, and default material values roughness 0.72 / metallic 0.0. Legacy
  defaults are a 45-degree warm sun at intensity 1.35, sky ambient `(0.18, 0.24, 0.34)`, and ground
  ambient `(0.07, 0.065, 0.055)`. Post-process defaults keep exposure at 1.0 and use ACES-fitted
  tonemapping with contrast 1.08. The scene pass draws a camera-oriented horizon/zenith sky gradient
  before meshes. Scene shading stays linear through tonemapping; output receives sRGB attachment
  conversion where available, otherwise explicit linear-to-sRGB encoding exactly once.
- Shadow visibility attenuates only direct sun/specular light. Hemispheric ambient remains unshadowed
  with a reduced blue sky tint so shadowed surfaces stay dark but readable.
- FXAA runs in the existing fullscreen composite pass before tonemapping. The saved World Settings
  toggle defaults on; editor UI and sandbox runtime consume the same scene values.
- `RendererStats` reports shadow-mesh submissions and CPU command-recording time for the latest
  shadow pass. It does not claim GPU timestamp duration.
- Packaged sandboxes must contain the new shadow/sky shaders as well as the scene and composite
  shader stages; no third-party code or assets are added.

## Alternatives considered

- **Two-cascade CSM:** deferred. The current starter arena fits one 2048 map; a second cascade adds
  pipeline/resource and sampling complexity before the reference scene needs the extra coverage.
- **PCF hardware comparison sampler:** manual 5 x 5 depth comparisons keep device feature needs
  minimal and allow an explicit, testable slope bias.
- **MSAA:** FXAA uses the existing single-sample HDR target and composite path, avoiding changes to
  scene render-pass sample counts and resolve resources.
- **Image-based lighting/PBR material schema:** deferred. Existing material, tint and texture inputs
  remain stable; roughness/metallic defaults are passed per draw for the current material model.

## Consequences and limits

- The sun depth pass adds one 2048² depth render and one draw per shadow-casting mesh each frame;
  this scale is suitable for the starter arena but has not been profiled on declared reference
  hardware.
- A single map spends resolution across the visible scene bounds. Large worlds may need frustum
  fitting, cascades or quality tiers after a measured use case.
- The pure helper test covers light-space bounds and sub-texel stability. Strict GPU coverage reads
  scene HDR pixels to compare a cube's floor shadow with an unshadowed floor point.
- The review follow-up lowered hemispheric fill and added the world-normal receiver offset after the
  first starter capture showed low face contrast and faint shadowing. The follow-up capture has
  visibly darker caster shadows and clearer face separation; PCF remains a fixed, non-random 5 x 5
  kernel.
- No assets were downloaded; dependency and license manifests are unchanged.

## Verification

- `renderer.lighting` checks clip-space bounds, texel snapping, invalid map dimensions, and bounds
  growth.
- `core.scene` checks v11 legacy defaults plus v12 `world-light`/FXAA save-load and invalid records.
- Strict Debug/Release `--gpu-tests` exercise static/skinned shadow submissions, FXAA, frame-graph
  transitions, validation/synchronization validation, and the pixel-darkening assertion.
- `renderer-visual-test.ps1` captures the project-backed starter arena before/after at
  `docs/agent/screenshots/starter-before.png` and `docs/agent/screenshots/starter-after.png`.
- Final CTest results: Debug **38/38** plus strict GPU **40/40**; Release **38/38** plus strict GPU
  **40/40**. clang-format **20.1.8**, `python scripts/check-format.py`, and `git diff --check` pass.

## Pending human verification

Open the starter project in `fps_editor`, select World Settings, edit sun direction/intensity and
ambient/sky colors, toggle Cast Shadows and FXAA, save/reload the scene, and verify undo/redo plus
Play/Stop preservation. Visually inspect the editor viewport and a moving/animated caster on the
native GPU. Review the one-map quality/performance trade-off and approve this ADR.
