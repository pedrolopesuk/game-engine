# ADR 0058: Post Process Volumes and project anti-aliasing

- Date: 2026-10-14
- Status: Implemented; native editor visual verification pending
- Owner: FPS Engine project
- Amends: ADRs 0032, 0034, 0043 and 0053

## Context

Final-image grading was stored on `WorldSettings`, so a level could have only one global grade and
could not blend camera-local effects. FXAA was also serialized as a per-level `world-post` flag even
though anti-aliasing is a project rendering choice and already has the `sg.AntiAliasingQuality`
scalability group.

## Decision

### Post Process Volume data

- `PostProcessVolumeComponent` is engine-owned generic scene/game-object data. The actor is a Box
  (the transformed unit box) or Unbound. It stores enabled, signed priority, blend radius in metres,
  blend weight in `[0,1]`, override mask, exposure, tonemapper, contrast, saturation and vignette.
- Override-mask bits 0–4 are exposure, tonemapper, contrast, saturation and vignette. Stable bits
  5–8 are reserved for bloom, depth of field, motion blur and a color-grading LUT. Reserved effects
  have no values or runtime implementation in this slice and their bits are rejected by v9 assets.
- `.fpsobj` **v9** adds the reflected `post-process-volume` component; v8 and earlier migrate
  sequentially without changing their component values. Scene **v21** adds a `post-process-volume`
  record to every actor; v20 and earlier migrate through the existing adjacent migration chain.
- A migrated legacy `world-post` record becomes one enabled Unbound volume per level with all five
  active property overrides enabled. A missing legacy record receives the former World Settings
  defaults. The old section is not written by v21 saves. Legacy per-level FXAA is retained only as
  `legacy-aa-migration 0|1` migration metadata until Project Settings v3 is explicitly saved; it is
  not an editable scene setting.

### Runtime resolution

- Begin with the former World Settings grade as fall-through defaults.
- Apply enabled Unbound volumes first, ordered by ascending priority and stable actor ID. Apply Box
  volumes afterwards using the same order. Higher priorities therefore win later in the stack;
  equal priorities are deterministic by actor ID.
- Box volumes use the active camera's distance to the transformed box. Inside the box, distance is
  zero; outside, blend weight fades linearly to zero at blend radius. Zero radius affects points in
  the box only. Effective weight is authored blend weight times the distance weight.
- Each overridden numeric property lerps from the currently resolved value. Unchecked properties
  are untouched and fall through. Tonemapper switches at half effective blend weight because its
  supported choices are discrete. Disabled/zero-weight volumes do not participate.
- `gameplay/fps` remains a consumer only; the resolver and serialized component stay in `engine/`.

### Anti-aliasing

- `project.fpssettings` **v3** adds `anti-aliasing-method none|fxaa` under Project Settings >
  Rendering. TAA and TSR keep reserved enum values but are not selectable or accepted in v3 files.
  v2->v3 migration defaults to FXAA.
- `sg.AntiAliasingQuality` remains per-user scalability: Low/Off disables FXAA; higher levels permit
  the project-selected method. The project method `None` always disables FXAA. The composite pass
  owns the actual FXAA switch; `PostProcessSettings` no longer contains an AA flag.
- For a pre-v21 level and pre-v3 settings file, the active level's old FXAA bit seeds the migrated
  project method in memory. Saving Project Settings writes the project-level choice; the scene
  migration marker prevents the old value from disappearing if the level is saved first.

### Editor

- Create > Volume > Post Process Volume creates a mesh-less, collision-free Box actor. Its actor icon
  is distinct; selected Box volumes draw transformed wireframe bounds and use the existing scale
  gizmo/Transform scale fields for resizing. Unbound volumes do not draw bounds.
- Details exposes mode, enabled, priority, blend radius, blend weight and a separate override checkbox
  for each implemented post-process field. Blueprint components use the existing Blueprint editor.
- Build > Map Check warns when enabled Unbound volumes share a priority and identifies stable actor-ID
  ordering as the tie-break.
- Asset editors continue to use their native OS windows.

## Alternatives considered

- **Keep post-process on World Settings:** rejected; it cannot represent local grades or blending.
- **Store FXAA on each volume:** rejected; AA is a project setting and is already quality-scaled.
- **Blend tonemapper enum values numerically:** rejected; switch discrete operators at 50% effective
  weight instead of assigning undefined intermediate values.
- **Implement bloom/TAA/TSR placeholders:** rejected; reserve their identifiers only until those
  features have real renderer consumers.

## Verification

- Scene tests cover v1–v20 migration, world-post conversion, FXAA-off migration metadata, v21
  round-trip, strict invalid ranges, and omission of `world-post` on save.
- `.fpsobj` tests cover v9 component round-trip and v7/v8 migrations.
- Renderer unit tests cover Unbound-first ordering, priority and stable-ID ties, override fallthrough,
  disabled volumes, linear distance blending, exact blend-radius edge, and zero-radius boundaries.
- Project settings tests cover v1/v2 -> v3 migration, `None`/`FXAA` round-trip and rejection of
  reserved methods. Scalability tests verify the project method and `sg.AntiAliasingQuality` gates.
- Debug/Release/GPU build and test results are recorded in `docs/agent/status.md` after the final gate.

## Limits and manual verification

Only exposure, tonemapper, contrast, saturation and vignette execute. Bloom, DOF, motion blur, LUT,
TAA and TSR are reserved. Tonemapper blending is a threshold switch, not a continuous transition.
The native editor still needs a human check of Create, icon selection, oriented wire bounds, scale-gizmo
resizing, Details override toggles, Map Check output and Project Settings > Rendering.
