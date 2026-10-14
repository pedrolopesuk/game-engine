# ADR 0053: Cascaded sun shadow maps, engine scalability and video settings

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0043 (the single 2048 sun shadow map), ADR 0051 (local shadow budget scaling and the
  project shadow budget as the "High" baseline); ADR 0058 moves the AA method from per-level
  `world-post` to Project Settings while preserving the `sg.AntiAliasingQuality` gate.

## Context

The sun shadowed the whole level with one 2048 map fitted to the scene bounds, so detail depended on
the level size, a long view could not keep near shadows crisp, and nothing about rendering cost was
adjustable: FXAA was a per-scene flag, VSync a console variable and everything else fixed. Unreal
solves both with Cascaded Shadow Maps on the Directional Light and the Engine Scalability Settings
(`scalability`, `sg.*Quality`, Game User Settings).

## Decision

### 1. Cascaded Shadow Maps for the primary directional light

- **Data (Directional Light component).** `dynamic-shadow-distance` (metres, 1..2000, default 80),
  `num-cascades` (1..4, default 3), `cascade-distribution-exponent` (1..4, default 3) and
  `cascade-transition-fraction` (0..0.5, default 0.1): Unreal's Dynamic Shadow Distance, Num
  Dynamic Shadow Cascades, Cascade Distribution Exponent and Cascade Transition Fraction. They live
  on `LightComponent` (Blueprint, scene actor, Details panel, multi-edit, reflection) and apply to
  the primary sun only. Without a Directional Light actor the World Settings sun uses the defaults.
  Scene **v18** appends the four fields to a present `light` record (v17 migrates with `80 3 3
  0.1`); `.fpsobj` **v6** (v5 migrates unchanged, omitted fields keep the defaults).
- **Splits** (`cascadeSplits`). Practical scheme: each boundary blends the linear and the
  logarithmic distribution with `lambda = (exponent - 1) / 3`, so exponent 1 is linear, 4 is fully
  logarithmic and Unreal's default 3 gives lambda 2/3 (80 m, 3 cascades: 0.05 / 9.3 / 22.4 / 80).
- **Fit and stability** (`fitCascade`). Each cascade is an orthographic map around the bounding
  sphere of its camera-frustum slice. The sphere radius depends only on the split depths and the
  projection (never on camera position or rotation), so the texel size is constant while the
  camera moves, and the sphere centre is snapped to whole texels in light space on all three axes:
  a fixed world point keeps its sub-texel position in the map, so shadow edges do not crawl or
  shimmer when the camera moves or turns. Casters between the slice and the light are covered by
  extending the depth range by the scene radius.
- **Reuse** (`refitCascade`). A map is fitted 10 percent (`cascadeFitSlack`) larger than its
  slice sphere and kept, bit for bit, while the next frame's slice sphere still lies inside it
  (same split depths, light direction, resolution and padding). Walking therefore re-fits the near
  cascade every few dozen frames and a far cascade only every few seconds; a kept cascade is
  re-rendered not at all. The cost is 10 percent texel density.
- **Rendering.** One depth `sampler2DArray` with a layer per cascade (the shadow frame-graph
  resource keeps one pass), the local-shadow depth pipeline reused with the cascade matrix pushed
  next to the model matrix. Casters are culled per cascade by bounding sphere against the cascade
  box; emissive effect meshes cast nothing. Like Unreal's cached shadow maps, work is reused where
  it is valid: a cascade whose matrix and casters are unchanged is not touched; when moving casters
  (skinned character, physics bodies, effect debris, actors without a collider) share a cascade
  with static ones, the static casters live in a per-cascade cache array that is re-rendered only
  when the matrix or a static caster changed, copied into the cascade each frame, and only the
  moving casters are drawn on top (a second compatible render pass with `LOAD`). Static means a
  placed collider that never moves.
- **Shader** (`scene.frag`). The cascade is chosen by view depth; the last `transition-fraction`
  of a cascade blends into the next, and the last cascade fades out to unshadowed at the shadow
  distance (`selectCascade` is the CPU mirror, tested). Per cascade the normal offset and the
  depth bias scale with that cascade's texel size and with the PCF radius, so offsets stay
  proportional from the nearest to the farthest cascade. PCF is (2r+1)^2 taps, r from scalability.
- **Stats.** `sunCascades`, `sunShadowCachedCascades`, `sunShadowStaticRenders`,
  `sunShadowTriangles`; `shadowDrawCalls` is now the total over cascades.

### 2. Engine scalability (Unreal's `scalability` / `sg.*Quality`)

Five presets (Low 0, Medium 1, High 2, Epic 3, Cinematic 4) are eight per-group levels; the
user can mix them ("Custom"). **High is the baseline and reproduces the project's own values**
(`project.fpssettings`); Low trades quality for cost, Epic/Cinematic add. Mapping (`resolveQuality`):

| Group (console) | Low | Medium | High | Epic | Cinematic |
|---|---|---|---|---|---|
| View Distance (`sg.ViewDistanceQuality`) far plane scale; also skips scenery beyond it | 0.35 | 0.6 | 1 | 1.25 | 1.5 |
| Anti-Aliasing (`sg.AntiAliasingQuality`) | Off | FXAA | FXAA | FXAA | FXAA (TAA slot reserved) |
| Post Processing (`sg.PostProcessQuality`) | tonemap only | + contrast/saturation | + vignette | Full | Full |
| Shadows (`sg.ShadowQuality`) max cascades / sun map / distance scale / PCF / local lights x / local res x | 1 / 1024 / 0.5 / 3x3 / 0.25 / 0.5 | 2 / 1024 / 0.75 / 3x3 / 0.5 / 0.5 | 3 / 2048 / 1 / 5x5 / 1 / 1 | 4 / 2048 / 1 / 5x5 / 1.5 / 1 | 4 / 4096 / 1 / 5x5 / 2 / 2 |
| Reflections (`sg.ReflectionQuality`) | Off | Off | Sky only | Sky only | Sky only (SSR/Lumen slot reserved) |
| Effects (`sg.EffectsQuality`) FX pool scale | 0.25 | 0.5 | 1 | 1.5 | 2 |
| Textures (`sg.TextureQuality`) max bitmap side | 256 | 512 | 2048 | 4096 | 8192 |
| Global Illumination (`sg.GlobalIlluminationQuality`) | Off (flat ambient) | Ambient | Ambient | Ambient | Ambient (screen-space/Lumen slot reserved) |

The light's own cascade settings are capped (count) and scaled (distance) by the Shadows level;
the project's Point/Spot budget is scaled (`scaleLocalShadowBudget`, power-of-two resolution).
Effects scale the project's FX pools when a session starts (`GameplayContent::setEffectPoolScale`,
never to zero). Textures downscale imported bitmaps larger than the cap with a box filter at upload
and re-upload when the level changes. Sky-only reflections add a Schlick-fresnel sky term scaled by
gloss (no authored material is glossy yet, so it is subtle).

### 3. Video / user settings (Game User Settings)

- **Fields** (`VideoSettings`): the eight scalability levels, resolution scale (`r.ScreenPercentage`
  25..200), frame-rate limit (`t.MaxFPS`, 0 = unlimited, else 10..1000), VSync (`r.VSync`, off by
  default), window mode (windowed, borderless, fullscreen) and horizontal field of view (`fov`
  60..120, default 90).
- **Storage decision.** A versioned user file, `user.fpsvideo` (v1, `key value` lines, strict:
  unknown/duplicate/missing keys and out-of-range values are rejected and the defaults used with a
  log line, the bad file left untouched; atomic save; no earlier versions exist yet, the shared
  `migrateVersionedDocument` table is wired). The game keeps it in `user-settings/` beside the input
  rebinding file; the editor keeps its own copy beside its other preferences
  (`FPS Engine/Editor/user.fpsvideo`), like Unreal's GameUserSettings vs editor per-user settings.
  `FPS_ENGINE_VIDEO_SETTINGS=<file>` overrides both; `FPS_ENGINE_VIDEO_CVARS="sg.ShadowQuality 0;
  r.ScreenPercentage 50"` applies console variables for one run (profiling). Project defaults stay
  in `project.fpssettings` (the High baseline); the user file only holds the player's choices.
- **Console** (editor `help` lists them; case-insensitive; a bare name prints the value; invalid
  values change nothing): `r.VSync`, `r.ScreenPercentage`, `t.MaxFPS`, `r.FullScreenMode` (0
  fullscreen, 1 windowed fullscreen, 2 windowed, as in Unreal), `fov`, `scalability [0..4|name]`
  and `sg.ViewDistanceQuality`, `sg.AntiAliasingQuality`, `sg.PostProcessQuality`,
  `sg.ShadowQuality`, `sg.ReflectionQuality`, `sg.EffectsQuality`, `sg.TextureQuality`,
  `sg.GlobalIlluminationQuality`.
- **Renderer.** `setQuality`, `setResolutionScale` (the scene color/depth targets are the window
  size scaled; the composite pass resamples with the existing linear sampler, HUD and UI stay at
  full resolution; changing it recreates the targets), `setMaxFps` (frame pacing in `render`).
  `Window::setDisplayMode` maps windowed/borderless/fullscreen (SDL desktop fullscreen, no video
  mode switch); the resolution of the window is therefore the display's.
- **Editor.** Settings > Engine Scalability (five presets, checked), Settings > Video Settings...,
  a "Scalability: <preset>" dropdown in the viewport toolbar (presets and "Video Settings...") and
  the Video Settings panel (preset, the eight groups with their console names, resolution scale,
  frame-rate limit, VSync, window mode, FOV, reset, resolved values and GPU pass times). The
  viewport and Play camera follow the FOV setting.
- **Sandbox.** Esc opens an in-game Video Settings menu (HUD bitmap font extended to capital
  letters; arrows select/change, Enter cycles, Esc closes) that pauses a running game, applies
  every change immediately and saves `user.fpsvideo`.

### 4. Diagnostics

`FPS_ENGINE_PROFILE=1` now also logs (editor and sandbox) GPU milliseconds of the shadow, scene and
present passes (Vulkan timestamp queries per frame slot, read back after the slot's fence), sun
cascade counts, draws and triangles, the scene target size and view-distance culls.
`FPS_ENGINE_PROFILE_ORBIT=<rad/s>` (editor) flies the viewport camera in a circle for moving-camera
measurements.

## Performance (Release, RTX 5070, editor 1280x720, starter arena, VSync off)

Before (single 2048 sun map, `main`): Play 237-251 fps, render 1.2 ms CPU. After, `FPS_ENGINE_TEST_AUTOPLAY=1`
(standing player, animated character; the editor build is CPU bound near 300 fps, so GPU
milliseconds show the preset cost):

| Preset | fps | GPU shadow ms | GPU scene ms | sun cascades x map | sun draws / triangles per frame |
|---|---|---|---|---|---|
| Low | 299-304 | 0.17 | 2.43 | 1 x 1024 | 8 / 42k |
| Medium | 292-297 | 0.54 | 2.40 | 2 x 1024 | 16 / 84k |
| High | 291-296 | 0.86 | 2.33 | 3 x 2048 | 24 / 126k |
| Epic | 298-300 | 0.72 | 2.20 | 3 x 2048 (the starter's light asks for 3) | 24 / 126k |
| Cinematic | 280-283 | 0.97 | 2.39 | 3 x 4096 | 24 / 126k |

Without the reuse described above (every cascade re-rendered every frame, measured while building
this) High ran at 134 fps with 5.5 ms GPU shadow time and 193 sun draws / 1.3 M triangles per frame;
the static-caster cache plus cascade slack removed that. Moving camera (`FPS_ENGINE_PROFILE_ORBIT=6`,
84 m/s): 311-315 fps for every preset with average GPU shadow time 0.13 (Low), 0.23 (Medium), 0.37
ms (High/Epic/Cinematic). Resolution scale at 1920x1080 borderless (High): scene GPU 1.74 ms at 50 %
(960x540), 1.84 ms at 100 %, 2.33 ms at 200 % (3840x2160); `t.MaxFPS 60` holds exactly 60 fps.
Limits of these numbers: the arena is small and vertex-bound on this GPU, so fill-rate effects
(resolution scale, shadow map size) are small; Epic equals High here because the starter has no
Directional Light actor (default 3 cascades) and no scene asks for more.

## Testing

- Unit: `cascade-tests` (split math, fit, texel snapping under translation/rotation, slack reuse and
  coverage over a 600-step walk, selection and blending), `video-settings-tests` (preset to group
  mapping, budgets, texture cap and downscale, effect pools, `user.fpsvideo` round trip, rejection
  and fallback, console parsing for every variable, menu model and HUD glyph coverage),
  `light-tests` (scene v18 / `.fpsobj` v6 round trip, v16/v17/v5 migrations, range rejection,
  agreement of the scene and renderer ranges), `gameplay-content-tests` (effect pool scaling),
  `platform-tests` (display modes).
- GPU (`integration.renderer`, strict validation incl. synchronization validation): near and far
  shadows resolved by different cascades; per-light distance and cascade count; Shadows level caps;
  the cache (sub-texel camera creep keeps cascades cached, a mover redraws only itself and the
  static shadow survives the copy); resolution scale; frame-rate limit; GPU timings; GI off.

## Limitations

- No TAA (the slot exists), no SSR/Lumen reflections, no screen-space or Lumen GI; reflections are a
  sky-only fresnel term. No mip chains exist, so there is no texture mip bias; the Textures level
  only caps the uploaded size. Effects take effect at the next Play / game start.
- Fullscreen is SDL desktop fullscreen (no video mode switch); borderless covers the display.
- Resolution scale above 100 percent allocates a larger scene target (a 4K target at 200 percent).
- The sun cascade cache needs a second depth array: sun shadow memory doubles (about 100 MB at three
  2048 cascades; 400 MB at three 4096 maps and 540 MB at four, Cinematic).
- Only the primary directional light has cascades; further directional lights stay unshadowed.
- Checked by hand in Release screenshots: the sandbox menu (Esc opens it, Enter cycles the preset,
  the file is saved), the editor toolbar dropdown and the Video Settings panel; borderless mode via
  `r.FullScreenMode 1`. Not exercised: the native Settings menu items, true fullscreen (mode 0) and
  the arrow keys in the sandbox menu (the automation could not send extended keys).

## Alternatives considered

- Fitting each cascade to the scene bounds (the old fit) or to the exact frustum slice: no stability
  or reuse; the sphere fit with texel snapping is the standard shimmer-free choice.
- Caching a whole cascade only (no static/dynamic split): useless in Play, where the character is
  animated every frame (High measured 134 fps).
- Storing the user settings in `project.fpssettings`: that file is a project asset shared by
  everyone; player choices belong in a per-user file.
