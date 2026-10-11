# ADR 0054: PBR materials (`.fpsmat`) and image-based lighting

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Scope: issue #25 (PBR/IBL); milestone 1 of the rendering programme
- Amends: ADR 0043 (Lambert + Blinn-Phong, fixed roughness 0.72 / metallic 0, fresnel sky
  reflection), ADR 0053 (the `sg.ReflectionQuality` toggle now selects IBL quality)

## Context

Every draw shades with Lambert + Blinn-Phong from one base-colour texture. Roughness and metallic are
hardcoded in C++ (`renderer.cpp` push constants), there is no normal, occlusion or emissive map, all
textures are uploaded as sRGB without mips, the importer rejects any glTF material beyond base
colour, and reflections are a fresnel-weighted sky gradient. Unreal's equivalents are the Material /
Material Instance assets, the default lit GGX shading model and Sky Light captured cubemaps.

## Decision

### 1. Material asset `.fpsmat` (`fps-material 1`)

- Text format read by `readDocument` (same `key value` rules as other gameplay assets).
- Fields: `parent` (optional `.fpsmat`, makes it a Material Instance: only overridden fields are
  stored), `base-color` (linear RGBA factor), `base-color-texture`, `normal-texture`,
  `normal-strength`, `orm-texture` (R occlusion, G roughness, B metallic — glTF/Unreal packing),
  `roughness`, `metallic`, `occlusion-strength`, `emissive` (linear RGB, nits-scale factor),
  `emissive-texture`, `opacity`, `opacity-texture`, `alpha-cutoff`, `blend-mode`
  (`opaque | masked | translucent`; translucent draws unlit-sorted until milestone 4), `two-sided`,
  `uv-mode` (`mesh | world-triplanar`), `uv-tiling`.
- Instance resolution is depth-first with a cycle check and a depth limit of 8.
- Actors and Blueprint mesh components get a `material` slot (Unreal's Element 0 material):
  scene **v19** writes `material "<path>"` after each entity's `texture` record, `.fpsobj` **v7**
  adds the mesh component's `material` field. v18 scenes and v6 Blueprints migrate with an empty
  slot (the engine default, no visual change). The existing texture stays and, when set,
  overrides the material's Base Color texture, so old content keeps its look. Blueprint
  instances render their Blueprint's material (Details shows it read-only); plain actors pick a
  `.fpsmat` in Details > Material (drag-and-drop from the Content Browser works).
- With a material assigned, its `uv-mode` applies; without one the UV mode follows the mesh kind.
  The renderer re-reads assigned `.fpsmat` files (and their parents) with the 250 ms resource
  recheck, so edits on disk show while the editor runs.
- Samples: `materials/polished-metal`, `glossy-plastic` and `glow-panel` (instances of the
  default).
- `projects/fps-sandbox/assets/materials/default.fpsmat` is the engine default (roughness 0.72,
  metallic 0) so no value lives in C++.

### 2. Textures

- Colour textures (`base-color`, `emissive`) upload as `R8G8B8A8_SRGB`, data textures (normal, ORM,
  opacity) as `R8G8B8A8_UNORM`; the material decides, not the file.
- Full mip chains generated on the GPU with `vkCmdBlitImage` (one level when the GPU cannot
  linearly blit the format); repeating trilinear + anisotropic samplers, one per level 1/2/4/8/16,
  clamped to the GPU limit. `sg.TextureQuality` Low/Medium/High/Epic/Cinematic selects
  1/4/8/16/16 (`ResolvedQuality::maxAnisotropy`); a change re-uploads imported bitmaps like the
  ADR 0053 size cap. This replaces the nearest-filtered, single-level sampling of ADR 0043.
- Missing slots bind 1x1 engine fallbacks: opaque white as colour (emissive) and as data (ORM,
  opacity), so the factors apply unchanged (glTF convention: texture x factor). An empty
  `base-color-texture` samples the engine grid checker (`assets/checker.bmp`, the ADR 0043 look).
  The flat-normal fallback arrives with normal maps (slice 4).

### 3. Shading

- Material set (set 0): base colour, ORM, emissive and opacity samplers plus a std140 `Material`
  uniform (factors, blend mode, UV mode, tiling, two-sided). One set per resolved surface, rebuilt
  and the old one retired when a texture revision or the Textures sampler level changes. Limit 256
  live surfaces.
- The engine default surface is `assets/default.fpsmat` beside the executable (copied from
  `projects/fps-sandbox/assets/materials/default.fpsmat`, packaged with the game). Until the
  scene material slot lands (slice 3b), every actor uses it, with the actor's texture as a Base
  Color override and the UV mode of its mesh kind (imported mesh = mesh UVs, primitive = world
  grid).
- Lambert diffuse keeps the ADR 0043 calibration (no 1/pi; light intensities assume it), so the
  GGX lobe is scaled by pi to keep the standard diffuse/specular ratio. Ambient specular uses the
  split-sum environment BRDF (analytic fit until the BRDF LUT of slice 5) over the sky gradient
  (reflections on) or the ambient term, with specular occlusion from AO.
- Masked clips below `alpha-cutoff`; Translucent behaves as Masked until the translucency
  milestone. Two-sided flips the shading normal on back faces (the scene pipeline does not cull).
- The ADR 0046 `tint.a > 1.5` unlit emissive marker for effects stays until effects move to
  materials.

- Default lit model: GGX/Trowbridge-Reitz NDF, height-correlated Smith visibility, Schlick fresnel,
  Lambert diffuse, `f0 = mix(0.04, baseColor, metallic)`; used for sun, clustered local lights and
  ambient. Roughness clamped to 0.045 (Unreal's minimum) to avoid specular aliasing.
- Tangent-space normal mapping without stored tangents (decided in slice 4, replacing the
  MikkTSpace-at-import plan): mesh-UV surfaces build a per-pixel cotangent frame from screen-space
  derivatives (Schueler); world-grid surfaces blend one whiteout-combined normal per projection
  axis (Golus). No vertex-format, `.fpsmesh` or skinning change, and CPU-skinned meshes work
  unchanged. glTF / OpenGL (+Y up) maps are expected. Limits: tiny shading differences from a
  baked MikkTSpace frame and mirrored-UV seams; stored tangents can come with the clustered
  (Nanite-class) mesh format. Shadow biases keep the geometric normal. Empty slot = a flat
  normal fallback; `normal-strength` scales XY.
- Specular occlusion from AO; emissive is added after lighting (replaces the `tint.a > 1.5` hack,
  which migrates to `emissive`).

### 4. Image-based lighting (Sky Light)

- Decided in slice 5: the sky is the analytic ADR 0043 gradient, so `engine/renderer/ibl.cpp`
  prefilters it on the CPU (pure, unit tested) instead of rendering it into a cubemap: a GGX
  importance-sampled RGBA16F cube whose mips (down to 4 texels) map linearly to roughness, plus a
  64² RG16F split-sum BRDF table (height-correlated Smith, matching the shader) built once. The
  cube is rebuilt when the reflected sky or the capture size changes (logged as
  `sky-reflection-captured`; ~16 ms at 64², ~210 ms at 256² in Release, with a GPU idle wait).
- The reflected sky follows the Sky Light's source, like its ambient (`scene::reflectionSky`):
  the World Settings gradient without a Sky Light, tinted by colour x intensity for "captured
  scene", the light colour above and its lower colour below for "specified colour". No new
  scene data was needed (scene stays v19).
- `sg.ReflectionQuality` (`ResolvedQuality::reflectionCaptureSize`): Low/Medium reflections are
  off (ambient through the BRDF table), High 64², Epic 128², Cinematic 256².
- Diffuse ambient stays the authored hemispheric Sky Light / World Settings term; diffuse
  irradiance from captures arrives with the GI milestone (Lumen-class).

### 5. Import

- glTF importer accepts normal, occlusion, metallic-roughness and emissive textures (external,
  TEXCOORD_0, no transform), all factors including `KHR_materials_emissive_strength`,
  double-sided and alpha mode; unlit and the other advanced extensions still fail clearly. The
  editor drop writes a content-addressed `imports/material-<hash>.fpsmat` and assigns it.
  Occlusion lands in the ORM slot only when glTF packs it into the metallic-roughness image (ARM);
  a separate occlusion image is not combined. One material per model remains (multi-material
  sections are later work).
- Poly Haven props use their full 1k sets (diffuse + `nor_gl` + ARM) through
  `materials/polyhaven/<prop>.fpsmat`, assigned in the arena Blueprints (now v7).

### 6. Editor

- Material asset editor (slice 6): `.fpsmat` is a Content Browser asset kind (Create > Material,
  double-click opens), edited in the schema-driven Details form with texture/parent pickers. An
  instance opens with its parent chain resolved and saves only the fields that differ from the
  parent. Live preview is in the level viewport instead of a separate preview sphere: unsaved,
  valid edits drive every actor using that material through `Renderer::setMaterialPreview` and
  revert when the editor closes or saves. A dedicated preview viewport (sphere / mesh) and
  "Create Instance" from Details are follow-ups.
- Material sets rebuild on value-only changes (hot reload and preview), not only texture changes.
- Debug view modes `r.ViewMode` (lit / unlit / normals / roughness / metallic / base colour) arrive in
  milestone 2 but the shader exposes the switch now.

## Consequences

- Visual change: metals and rough surfaces look physically plausible; existing scenes keep their
  look within energy-normalisation differences (screenshot check before/after).
- New shaders: `ibl-capture`, `ibl-irradiance`, `ibl-prefilter`, `brdf-lut` (compute or fullscreen).
- Per-draw material moves from push constants to a material descriptor set (set 0 grows to 5
  samplers + a small UBO); draws are sorted by material to limit rebinds.
- Rows added to `file-formats.md` (`.fpsmat`, scene v19, `.fpsobj` v7, `.fpsmesh` tangents).

## Slices (each gated: format → Debug → Release → GPU tests → diff check)

1. `.fpsmat` parse/instance/migration + unit tests (no rendering change).
2. Mips + trilinear/anisotropic sampling under `sg.TextureQuality` (screenshot check).
3. a) Colour-space split, 1x1 fallbacks, GGX shading, material descriptor set reading the
   engine default `.fpsmat` (screenshot check). b) Scene v19 / `.fpsobj` v7 material slot,
   Details panel slot.
4. Tangents + normal/ORM/emissive maps; importer accepts full glTF materials; Poly Haven re-import.
5. IBL capture/convolution/BRDF LUT + `sg.ReflectionQuality` wiring.
6. Material editor + live preview; docs (`file-formats.md`, HANDOFF, status).
