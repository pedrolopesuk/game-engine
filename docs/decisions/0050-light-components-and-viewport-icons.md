# ADR 0050: Light components, Sound Emitter actors and editor viewport icons

- Date: 2026-10-09
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Amends: ADR 0043 (sun, sky and ambient), ADR 0046/0048 (effects), ADR 0049 (instance
  overrides)

## Context

The level's looping signal emitter was invisible in the editor: its Blueprint has only an
AudioEmitterComponent, so it has no mesh to draw or click. The only light was the World Settings
sun (ADR 0043); there was no way to place a sun, point or spot light the way Unreal does, and the
muzzle flash could not light the scene (HANDOFF known issue: "no point lights").

## Decision

### Data

- **`LightComponent`** (`engine/scene/game-object-components.hpp`): `type` (Directional, Point,
  Spot), `enabled`, linear `color` (RGB 0..1), `intensity`, `radius` (attenuation, 0.1..1000 m),
  `sourceRadius` (0..10 m), `innerConeDegrees` / `outerConeDegrees` (0..89, outer >= inner) and
  `castShadows`. Directional intensity uses World Settings sun units (0..16); Point/Spot intensity
  is the radiance at 1 m (0..100000). `lightError` validates ranges. Lights shine along the actor's
  local **-Y** axis, so an unrotated Spot/Directional light points straight down.
- It is a reflected Blueprint component (`component light`, **`.fpsobj` v4**; v3 migrates
  unchanged; a `light` block in a v1-v3 file is rejected) and an optional scene-entity record with
  the Destructible/Explosive inherit/override rule: `Entity::light` empty inherits the
  Blueprint's light, a value overrides it for that instance (whole component, like ADR 0047).
- **Sound Emitter actor.** `Entity::audio` is an optional `AudioEmitterComponent` with the same
  rule, so a plain actor can be an emitter (Unreal's Ambient Sound) and an instance can override
  its Blueprint's emitter. Scene-level emitters may have an empty clip (silent) so a freshly
  created one is valid (`audioEmitterError`).
- **Scene v16** ends each entity block with `light 0 | light 1 <type> <enabled> <r> <g> <b>
  <intensity> <radius> <source-radius> <inner> <outer> <shadows>` and
  `audio 0 | audio 1 "<wav>" <gain> <loop> <min> <max> <bus> <curve> <priority>`. v15 migrates to
  `light 0` / `audio 0`.
- **`.fpsfx` v2** adds an optional transient light to an Effect: `light-intensity` (0 = none),
  `light-color`, `light-radius`, `light-lifetime`, `light-offset` (metres along the spawn
  direction). v1 migrates unchanged. `project.fpssettings` gains `max-effect-lights` (default 8).
  The shipped muzzle flash and barrel explosion now carry lights.

### Runtime

- **Sun.** If the rendered scenario contains an enabled Directional Light, the first one replaces
  the World Settings sun direction, colour, intensity and shadow flag
  (`scene::effectiveWorldLighting`); sky, ambient and horizon colours still come from World
  Settings. Without one, World Settings is unchanged (existing levels look identical). Only one
  directional light is used, so there is still a single sun shadow map.
- **Local lights.** Each frame the renderer gathers enabled Point/Spot lights from the scenario
  entities, drops black/invalid ones and those whose influence sphere is entirely behind the
  camera, and keeps the 64 most important (`intensity * radius^2 / (1 + gap^2)`, gap = distance
  from the camera to the influence sphere; stable for ties) - `renderer::selectLights`. They are
  appended to the existing frame uniform (4 vec4 per light, 4 KB) and shaded forward in
  `scene.frag`: inverse-square falloff clamped inside the source radius (min 5 cm) times the
  window `(1 - (d/r)^4)^2`, which is exactly zero at the radius; spot cones use
  `smoothstep(cos outer, cos inner, cos angle)`. Diffuse and the existing Blinn-Phong specular
  add to the sun term before HDR tonemapping. `RendererStats` reports `localLightCandidates` and
  `visibleLights`.
- **Transient lights.** `EffectSystem` keeps a pool of effect lights (capacity from project
  settings, oldest evicted first). Each is emitted as a mesh-less render entity carrying a Point
  `LightComponent` whose intensity fades with `(1 - age/lifetime)^2`, so gameplay effects light
  the scene through the same path as level lights.
- Sandbox and editor Play start emitters from resolved entities, so Blueprint components, Sound
  Emitter actors and instance overrides all play.

### Editor

- **Viewport icons** (`projects/fps-editor/viewport-icons.hpp`): every resolved actor with a light,
  a sound emitter or no visible mesh gets a screen-facing icon drawn with the ImGui draw list (no
  art assets): sun, bulb, spotlight, speaker or a generic diamond, tinted by the light colour and
  ringed when selected. A click inside an icon selects it before mesh picking (icons are drawn on
  top), Shift/Ctrl edit the multi-selection, and the transform gizmo appears for mesh-less actors.
  Icons are hidden in Play and toggled by View > Show Icons (on by default, also in the viewport
  context menu).
- **Helpers for the selected actor:** sound emitter inner/falloff spheres, point light radius
  sphere, spot inner/outer cones to the radius, directional light arrow.
- **Create > Light > Directional / Point / Spot** and **Create > Audio > Sound Emitter** (native
  menu, command palette and viewport context menu) create mesh-less, collision-free actors.
- **Details:** Light and Sound Emitter sections with Alt+click reset, mixed values and per-field
  multi-edit propagation. Blueprint instances show the inherited component read-only with an
  **Override** checkbox and **Edit Blueprint**; the Blueprint editor has **Add Light** and edits
  the component.

### Level

`starter_arena` gains two "Ruin Lamp" Blueprint instances in the south ruin (one overrides its
light with a dimmer, smaller warm light) and a "Target Spotlight" aimed at the targets. The
looping signal emitter now shows its speaker icon.

## Consequences

- Lights and emitters are data: Blueprint components, scene records and effect fields, all
  versioned with migrations and round-trip tests.
- Cost: one 4.4 KB uniform update per frame and a per-fragment loop over the visible lights
  (typically < 10). No clustering yet; 64 lights covering the whole screen would be expensive.

## Limitations

- Point and Spot lights cast no shadows (`castShadows` only affects Directional).
- No frustum culling beyond "influence sphere behind the camera", no light clustering/tiling.
- Lights affect opaque scene geometry only; unlit emissive effects are unchanged.
- No sky light component: hemispheric ambient stays in World Settings.
- Icons are drawn over geometry (not depth-tested), so an icon behind a wall can still be clicked.
- Only the first enabled Directional Light is used; additional ones are ignored silently.

## Verification

`rendering.lights` (formats, migrations, rejection, sun override, selection/falloff, effect light
lifecycle and caps, icon layout/picking, created actors, multi-edit), updated scene/destruction/
game-object/starter-project tests, and GPU readback in `integration.renderer`: point light lit vs
unlit and zero beyond the radius, spot centre vs cone edge vs outside, Directional Light actor
replacing a disabled sun.
