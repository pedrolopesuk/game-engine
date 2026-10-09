# ADR 0051: Local light shadows, clustered forward lighting, Sky Light, multiple directional lights and depth-aware viewport icons

- Date: 2026-10-09
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0050 (resolves its Limitations), ADR 0043 (sun, sky and ambient)

## Context

ADR 0050 left five gaps against Unreal: Point/Spot lights cast no shadows, every local light was
shaded by every pixel (64 lights at most), ambient could only come from World Settings, only the
first Directional Light was used (the rest were silently ignored) and viewport icons were drawn
over geometry and stayed clickable behind walls.

## Decision

### 1. Point and Spot light shadows (Unreal: Cast Shadows, Shadow Bias, Shadow Slope Bias)

- **Data.** `LightComponent::castShadows` (already stored) now also applies to Point/Spot, plus
  `shadowBias` and `shadowSlopeBias` (0..1, 0.5 neutral, like Unreal's defaults). Existing lights
  keep `castShadows` as authored (off for old Point/Spot), so no existing level changes. New
  Create > Light > Point/Spot actors start with shadows on, like Unreal.
- **Maps.** A Spot light renders one perspective map covering its outer cone (+1 degree margin).
  A Point light renders six 90-degree faces of a cube (+X -X +Y -Y +Z -Z, `pointShadowFace`) with a
  two-texel guard band. All maps live in one depth `sampler2DArray`; the shader picks the face from
  the dominant axis, so no cube image or cube-array feature is needed.
- **Budget (project settings, `project.fpssettings`, Lighting).** `max-shadowed-lights` (default
  8, 0..16), `shadow-resolution` (default 512, 256..2048) and `shadow-layers` (default 24,
  0..48: a Spot uses 1 layer, a Point 6). Each frame the importance-ranked visible lights are
  walked in order (`allocateLocalShadows`): a requesting light gets layers while the light budget
  and layers last; one that does not fit falls back to **unshadowed** and later (cheaper) lights may
  still fit. The renderer applies the settings (`Renderer::setShadowSettings`); a change recreates
  the array on the next frame. Fallbacks are reported in `RendererStats::shadowFallbacks` and in the
  editor Output Log / Map Check.
- **Filtering and bias.** `scene.frag` does 3x3 PCF with a manual depth compare. Receivers offset by
  a normal offset and a linear depth bias that both scale with the shadow texel size at the
  receiver (`2 * depth * tanHalf / resolution`): depth bias = texel * (1 + 4 * Shadow Bias + 3 *
  Shadow Slope Bias * tan(theta)); normal offset = texel * (0.5 + 2.5 * Shadow Slope Bias) *
  (0.3 + sin(theta)). The shadow pipeline adds a small raster bias.
- **Cost control.** Casters are culled per layer by influence sphere and shadow-frustum test
  (`sphereInViewProjection`); emissive effect meshes cast nothing. Like Unreal's cached shadow maps
  for stationary lights, a layer is re-rendered only when its light matrix or any caster inside it
  changed (FNV-1a fingerprint of matrix, resolution, caster transforms, mesh and revision); animated
  (CPU-skinned) casters in range force a redraw. A static scene therefore costs no shadow draws.
  Layers are a new frame-graph resource (`local-shadows`) with its own pass.

### 2. Clustered forward lighting

- A 16 x 9 x 24 froxel grid with exponential depth slices from the camera near to far plane
  (`clusterSlice`). Each frame `assignLightsToClusters` stores, per cluster, the lights whose
  influence sphere may touch it (conservative sphere-to-cluster-box bounds, monotonic `a / z`
  extremes at the depth endpoints), capped at 64 lights per cluster (the most important win;
  the dropped count is `clusterOverflow`).
- Lights moved from the 4 KB frame uniform to a 36 KB std430 buffer (`LocalLight`, 144 bytes with a
  spot shadow matrix); the cluster ranges and index list are a second storage buffer. Both are
  per-frame-slot host-visible buffers. `scene.frag` finds its cluster from `gl_FragCoord`, view
  depth and the camera uniform and loops over only that cluster's lights.
- Visible light limit raised from 64 to **256** (`maxVisibleLights`). CPU cost is ~0.03 ms/frame on
  the starter level (`lighting-cpu` in the editor profiler line).
- Stats: `clusterOccupied`, `clusterMaxLights`, `clusterAssignments`, `clusterOverflow`.

### 3. Sky Light (Unreal: SkyLight)

- `LightType::Sky`, an actor with the same `LightComponent` (Blueprint component and scene record).
  `intensity` (0..16) scales the ambient; `skySource` is **Captured Scene Sky** (the World Settings
  horizon/zenith gradient, averaged and halved to ambient scale, tinted by `color`) or **Specified
  Colour** (`color`); `lowerColor` is the lower hemisphere colour. Upper = source * intensity,
  lower = `lowerColor` * intensity, clamped to World Settings' 0..4.
- While an enabled valid Sky Light exists it **replaces** the World Settings hemispheric ambient
  (`skyAmbient`/`groundAmbient`); the sky gradient (horizon/zenith colours) stays World Settings.
  Without one World Settings is the fallback. Several Sky Lights: the first is used, the others are
  reported (Details, Output Log, Map Check).
- It is a diffuse ambient term (hemisphere lerp by normal.y, as before); there is no captured
  cubemap, so no specular sky reflection.
- Editor: Create > Light > Sky Light (native menu, command palette, viewport context menu), a dome
  icon, Details (Source, Intensity Scale, Light Colour, Lower Hemisphere, multi-edit, Alt+click
  reset) and Blueprint support through the reflected `light` component.

### 4. Viewport icons respect depth

- **Method: CPU ray test**, not a GPU depth readback. A readback would lag a frame, need a sync per
  icon and a second copy path for the editor viewport; the editor already picks against the
  oriented bounding boxes of mesh actors, so the segment from the camera to the icon is tested
  against the same boxes (`iconOccluded`): what you cannot click you also cannot see through.
- An icon is **occluded** when an opaque mesh actor's box (not the icon's own actor, not translucent
  or emissive, not one that contains the icon or the camera) is hit between the camera and the
  icon (5 cm margin). Occluded icons are drawn faded (28 % alpha) and `pickIcon` skips them, so the
  click falls through to the geometry in front. The check is per icon and per frame on CPU.
  Limitation: bounds are boxes (like mesh picking), so a non-box mesh can hide icons its silhouette
  does not cover.

### 5. Multiple directional lights

- Up to **4** enabled Directional Lights light the level. One is the primary / Atmosphere Sun:
  `LightComponent::atmosphereSun` (the first marked wins, else the first enabled). It replaces the
  World Settings sun values and owns the single sun shadow map. The others add diffuse and
  specular **without shadows** (uniform array of 3 extra lights in `scene.frag`). A fifth and
  later light is ignored and counted (`ignoredDirectionalLights`).
- The sky gradient is World Settings (it has no sun disc), so the primary sun drives lighting and
  shadows only.
- **No silent ignores:** `scene::lightingDiagnostics` produces "Multiple directional lights: X is
  the sun; others light without shadows", "Multiple directional lights are marked Atmosphere Sun",
  "Directional light limit: only 4 are used; ignored: ..." and "Multiple Sky Lights: ...". The editor
  shows them in the light's Details (per actor), appends new ones to the Output Log with `Warning:`
  and logs `event=lighting-warning`; **Build > Map Check** lists all current ones (and shadow-budget
  fallbacks) in the Output Log on demand.

### Formats

- `.fpsobj` **v5**: new light fields `shadow-bias`, `shadow-slope-bias`, `atmosphere-sun`,
  `sky-source`, `lower-color` and light type `sky` (3); v4 (and older) migrate unchanged because
  omitted fields keep their defaults.
- Scene **v17**: the `light` record gains `<shadow-bias> <shadow-slope-bias> <atmosphere-sun>
  <sky-source> <lower-r> <lower-g> <lower-b>`; v16 migrates by appending the defaults
  (`0.5 0.5 0 0 0.07 0.065 0.055`).
- `project.fpssettings`: additive `max-shadowed-lights`, `shadow-resolution`, `shadow-layers` (no
  version change; omitted fields keep the defaults).
- Shipped content: the ruin lamps and target spotlight Blueprints are v5 with `cast-shadows 1`.

## Consequences

- Cost: one extra frame-graph pass (a barrier and, only when a light's casters changed, one
  render pass per layer) and two storage buffers per frame slot. Measured in the editor Play
  (Release, starter arena, FPS_ENGINE_PROFILE=1): 170 fps / 2.9 ms render before; with 3 shadowed
  local lights, 13 layers and clustering 150-225 fps / 1.7-3.2 ms render depending on machine
  load (shadows off in the same run: 2.9 ms, i.e. the same as before). Light gather, clustering
  and upload cost ~0.03 ms CPU; 14 shadow draws per frame remain (the animated bot in range).
  Re-drawing all casters for 13 layers every frame (no culling or cache) measured ~22 ms render on
  this level (heavy Poly Haven meshes), which is why per-layer culling and caching are part of the
  decision.
- GPU memory: the layer array is `resolution^2 * 4 B * layers` (default 25 MB).
- The primary sun still has one 2048 map (no cascades).

## Limitations

- Local shadows are opaque-depth only (glass and translucent meshes cast like opaque ones); no
  contact/soft penumbra beyond 3x3 PCF; the cache key does not see changes to a CPU-skinned
  caster's pose except by always redrawing lights it is near.
- At most 256 visible lights and 64 per cluster; a Point light costs six layers.
- Clustering is CPU-side per frame; there is no compute pass or depth-bounded cluster culling.
- The Sky Light is ambient diffuse only (no cubemap capture, no sky occlusion).
- Directional lights other than the primary never cast shadows and the sky gradient does not
  follow the sun.
- Icon occlusion uses actor bounding boxes, not triangle depth.

## Verification

`rendering.lights` (formats v17/v5 and migrations, rejection, multiple directional selection and
diagnostics, Sky Light replace/fallback/captured/specified, clustering coverage and the 200-light
bounded-cluster test, cluster cap/overflow, shadow budget allocation, cube face/spot matrices,
frustum caster culling, icon occlusion and click-through, created Sky Light, multi-edit) and GPU
readback in `integration.renderer`: 196 lamps vs their four neighbours, empty clusters unaffected,
spot and point shadow vs lit floor with and without Cast Shadows, cached layers and redraw on
caster motion, budget fallbacks and live budget/resolution change, 1-5 directional lights, Sky Light
replace and fallback, validation-clean.
