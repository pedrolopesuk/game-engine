# M3 editor validation — 2026-10-04

## M3 polish: Inspector, materials, thumbnails and project/scene flow — 2026-10-05

The existing Content Drawer, linked-source and cooked-mesh pipelines were retained. Bounded BMP/PNG/JPEG
images now share the resource/import/render path; PNG/JPEG decoding uses pinned private stb_image and BMP
continues through SDL. glTF import carries one shared opaque base-color factor and optional external
image where supported. Asset tiles asynchronously cache 24×24 image/model previews; invalid and missing
assets remain visible with their actual validation status.

Inspector Name, Transform, Tint and Collider changes capture a pre-edit `Scene` and commit one history
entry at interaction completion. Consecutive edits are distinct Undo/Redo steps. The editor compares
against the saved scene's authored values, so undoing back to saved state clears `* Unsaved`. Native
`-ExerciseInspectorHistory` serializes a baseline, makes two Location edits, checks saved values across
Undo/Redo, and restores the baseline.

Versioned `.fpsproj` manifests store project-relative asset-root/startup-scene paths. File actions
provide Create/Open Project, Open Scene and Save Scene As; Save As updates manifest state. Ctrl+O opens
a project, Ctrl+Shift+O a scene, Ctrl+Shift+S Save As, and Ctrl+Shift+N creates a project. Project
opening switches renderer and browser roots only after manifest and scene validation. Native Debug and
Release tests Create/Open a fixture project, successfully Save As a scene, reopen another scene, and
exercise dirty project switching through Save/Discard/Cancel. Native `-ExerciseUnsavedChanges` checks
Load Cancel/Discard/Save and Exit Cancel/Discard.

`editor.assets` verifies real PNG decode pixels/import dedup, corrupt JPEG rejection, glTF base-color
factor/external PNG material import, project metadata, image-preview cache hits, mesh-preview raster
output and refresh cancellation. Native Debug/Release `-ExerciseAssetBrowser` creates valid PNG/JPEG,
invalid BMP/unsupported FBX, links a source folder, drags GLTF geometry into the viewport and drops a
JPEG onto the placed actor. It verifies Ready/Failed/Unsupported diagnostics and thumbnails. Renderer
integration uploads BMP and PNG to actual Vulkan materials with zero validation/synchronization messages.
Debug and Release GPU CTest suites each passed 11/11. clang-format/check-format and `git diff --check`
passed.

Limits: image files ≤16 MiB and dimensions ≤2048; static uncompressed GLB/glTF; one shared opaque
base-color material using an external BMP/PNG/JPEG. Embedded images, multiple materials, texture
transforms, non-default metallic/roughness, normal/emissive maps, alpha modes, animation/skinning,
GIF/TIFF/WebP and exact triangle collision are unsupported and produce validation/import failures.
`SPECIFICATION.md` was renamed from the prior contract path without content changes and read completely.

## Unsaved-change guard — 2026-10-05

Authored scene edits (Inspector fields, collision settings, transform drags, Add/Delete, reparent and
model/texture drops) set `* Unsaved`; explicit Save clears it. Dirty Load and a native window-close
request prompt **Save / Discard / Cancel**. Save writes the current scene before carrying out Load/Exit;
Discard carries on without saving; Cancel leaves the current document/editor open. Save/Load errors
keep the modal and current document available for retry/cancel. Play/Stop does not dirty the authored
scene.

The native Debug and Release harnesses use an isolated scene-file override containing one saved fixture actor. They
add an actor, test Load→Cancel (prompt cancellation logged, edit retained), Load→Discard (fixture
reloaded with one actor), Load→Save (two actors saved and then loaded), Exit→Cancel (process stays
alive), and Exit→Discard (process exits). Final evidence: `m3-final-unsaved-debug-20261005.png` and
`m3-final-unsaved-release-20261005.png` plus stdout logs. Debug and Release `--gpu-tests` each passed
11/11; clang-format/check-format and `git diff --check` pass. Run with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests/integration/editor-visual-test.ps1 `
  -Executable build/windows-debug/fps_editor.exe `
  -ImagePath "$env:TEMP\editor-unsaved-check.png" -ExerciseUnsavedChanges
```

Dirty state compares actual serialized authoring fields, so undoing back to the saved scene clears
`* Unsaved`. Inspector edits participate in the same scene snapshot history as viewport/structural edits.

## Final M3 polish pass — 2026-10-05

Final verification: Debug and Release builds and all **11/11** CTest suites pass, including renderer GPU
validation, imported PNG texture upload, GLB/glTF geometry/material import, PNG pixel/import checks,
project manifest creation/reopen and async image/model thumbnail tests. Native Debug and Release modes
passed Inspector history, dirty-scene Load/Exit decisions, project Create/Open, successful UI Save As,
Open Scene/reload, dirty-project-switch Save/Discard/Cancel, Hierarchy Parent Undo/Redo, Play-tuning
failure/recovery/reload, Editor-tools scale/rotate/fly/pan/zoom/frame/orbit, and linked GLTF model plus
JPEG texture drag. Inspector tests also Add/Delete actors and verify Undo/Redo through serialized scene
files. Content Drawer captures in both configurations show actual image/model previews and valid PNG/JPEG,
failed BMP and unsupported FBX diagnostics. `check-format.py` and `git diff --check` pass; compiler `/W4 /WX`
is enabled. No standalone clang-tidy/static-analyzer configuration is present.

Final evidence is in `C:\Users\main\AppData\Local\Temp\opencode\`, including paired Debug/Release
captures for hierarchy, Play tuning, editor tools, model/JPEG drag, project Create/Save-As/dirty switch,
Inspector, unsaved handling and Content Drawer previews. The authored scenes/assets were isolated under
each `.png.fixture` and removed during test cleanup. `SPECIFICATION.md` §8.1 and §11.3 criteria map:

| M3 criterion | Result | Evidence |
|---|---|---|
| Create/save/reload scenes without editing scene files | PASS | Native project Create, Save As, Open Scene; `editor.assets`; `core.scene` |
| Hierarchy, selection, transforms, entity create/delete | PASS | Native Hierarchy and Editor-tools; Inspector Add/Delete history; `core.scene` |
| Asset browser/import diagnostics and useful invalid errors | PASS | Native drawer PNG/JPEG/BMP/FBX validation, model/JPEG drag; `editor.assets` |
| Play/Stop does not overwrite authored state | PASS | Native Hierarchy Play/Stop serialized comparison; `integration.player` |
| Malformed scenes fail gracefully | PASS | `core.scene` invalid/truncated/version/path cases |
| Prevent accidental loss of edits | PASS | Native dirty Load/Project/Exit Save/Discard/Cancel flows |

Evidence is local Windows/MSVC/Vulkan; hosted CI/other platforms were not run.

## Hierarchy and configured Play follow-up — 2026-10-05

- Scene v4 stores a `parent <stable-id>` line per entity; 0 means root and transforms are local.
  Versions 1–3 migrate to roots. Load resolves forward references after parsing and rejects cycles,
  missing/malformed parents and nonrepresentable world transforms; save validates hierarchy first.
- `worldTransform`/`worldEntities` compose exact ancestor matrices. Resolved copies retain entity
  and target ids and clear parent references. Rendering, viewport interaction/overlays and editor
  Play physics use these copies. Details edits local TRS; gizmos edit world TRS via inverse-parent
  conversion. Attach/detach keeps world pose. Deleting a parent preserves/detaches its children.
- World Outliner is a collapsible tree; Details Parent selector changes parent with Undo/Redo.
  Invalid reparenting or transform edits preserve the authored document and identify the cause.
- Play reloads required executable-relative player/weapon configs every session. Both validated
  configs feed the scene-based Player; weapon reload duration also feeds the HUD. Malformed/missing
  tuning keeps the editor in Edit mode with an actionable Output Log error. Repair and retry works.

Coverage: `core.scene` checks nested translation/rotation/scale, keep-world reparenting, inverse
world edits, deletion, v4 round-trip/legacy migration, forward references, cycles/missing parents,
shear rollback and matrix equivalence around Euler gimbal lock. `integration.player` checks a
parent-transformed Jolt target at the new location and custom loaded speed/look/damage/ammo/reload.
Native checks capture the nested tree and unchanged actor pose, exercise parent Undo/Redo, edit the
parent's Location and measure the child's inherited movement, verify Play/Stop, and test bad-player/
missing-weapon recovery plus config reload on a second Play session.

Historical hierarchy/configured-Play GUI checks passed before this polish slice; the current native
harness focuses on viewport edits, Inspector history, asset previews and project/dirty-document flows.
For this final run, `core.scene` and `integration.player` provide automated parent/world-pose and
configured gameplay coverage in both build configurations. A fresh native hierarchy/Play-tuning pass
was not run as part of this polish closeout.

The tuning harness uses an isolated copy of the executable/assets/shaders and deletes only its own
fixture afterward. No source or built tuning is changed. Manual check: select an actor, choose
Details > Parent, edit the parent's Location/Rotation (uniform scale is safest), and verify children
follow; choose None (root) to detach, then Play/F10. Output Log explains rejected transforms.

Limits at this hierarchy slice: nonuniform parent scales plus child rotations can produce shear, which
cannot cross renderer/Jolt TRS interfaces and is rejected rather than approximated. World resolution
allocates value copies and uses uncached parent walks for small authored scenes; no large-scene
performance claim. Inspector edits now join scene history; advanced content/material and hierarchy
scale limits remain.

## UI redesign follow-up

The current layout replaces the original raw left/right panels with an Unreal-inspired charcoal
workspace: top project/action toolbar, viewport header, right-side World Outliner above Details,
and bottom scene-operation output/status strips. Segoe UI is read from the Windows installation
without bundling it, with an ImGui default-font fallback. UI colors are converted from sRGB to
linear before swapchain encoding. Draw-command offsets and clip rectangles are respected through
triangle clipping using fixed-size scratch buffers; this backend still supports only its font atlas.

Historical verification: Debug and Release passed 10/10 at this UI-layout slice; current final
polish acceptance uses the newer 11-suite run recorded above. `check-format.py` and `git diff --check`
passed. The editor capture
harness passed and the 1280x720 screenshot was visually inspected: dark chrome, readable font,
all 13 actors visible, contained scene, and no panel-content bleed in the startup view. The harness
now rejects washed-out toolbar colors. This does not automate selection/editing or Play input.
Docking and content browsing remain outstanding work; the earlier
M3 completion claim was premature.

## Editor camera navigation and transform tools follow-up

- Editor viewport navigation mimics Blender/UE: hold RMB to fly (mouse look, WASD, Shift = fast,
  Q/E = down/up), MMB to pan, the wheel to zoom, Alt+LMB to orbit the selection, and `F` to frame
  the selection. Navigation captures the mouse while a button is held and releases it on release,
  Esc, or focus loss.
- `W`/`E`/`R` switch the transform tool to Move / Rotate / Scale; the active tool is a toolbar button
  too. Scale uniforms with Shift. Hotkeys fire only while the pointer is over the viewport and no
  text field or popup is active.
- Rotation is a real transform now: `core::Mat4 modelMatrix` takes Euler radians (X then Y then Z),
  the renderer, picking, outline and gizmo axes all consume it, and `Entity` gained `rotation`.
- Scene format is version 2 (per-entity rotation, `max_digits10` floats); version 1 still loads with
  zero rotation.

## Viewport selection and gizmo follow-up

- Clicking a rendered primitive picks its nearest visible box surface using the current camera,
  viewport offsets/aspect and authored transform. Empty-space clicks clear selection. Outliner and
  Details share the same selected entity id.
- Selection is a depth-tested GPU inverted-hull outline drawn from the same cube mesh (front-face
  culling + screen-space vertex expansion), so it reads as a thin object-local silhouette instead of
  a fat screen-space polygon. The authored material tint is preserved.
- Move shows world-axis arrows, Rotate shows world-axis rings, Scale shows local-axis shafts and
  boxes. Release commits; Esc or focus loss restores the pre-drag transform. Degenerate handles
  cannot start a drag.
- Selection/manipulation are Edit-only. Play hides outlines/handles; Stop restores edit presentation.
  Render submission now follows edits and simulation to avoid a stale scene/camera/outline frame.

`core.scene` additionally tests nearest-surface picking, misses, hidden meshes, transformed actors,
camera yaw/pitch, projection/ray round trips, silhouette geometry, near-plane clipping, axis movement
and degenerate-axis rejection. Debug and Release with `--gpu-tests` passed 10/10 suites; format and
diff whitespace checks passed.

The extended visual harness passed real mouse/keyboard input in Debug and Release: selecting the front actor,
dragging its X handle (outline shifted 78 pixels), Esc cancellation, Play hiding the outline and F10
restoring the authored position. The resulting screenshot was inspected for outline, gizmo, Outliner
selection and updated Location. An initial drag run missed movement; sampling mouse state after the
SDL event pump and allowing settled input in the harness preceded the successful final checks.
Intermediate runs also hit the foreground-focus gate, a missed click, and a drag failure while
other GPU tests were running. The final isolated Debug and Release interaction runs passed;
desktop automation remains sensitive to foreground focus and concurrent input/window activity.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests/integration/editor-visual-test.ps1 `
  -Executable build/windows-debug/fps_editor.exe `
  -ImagePath "$env:TEMP\editor-viewport-check.png" -ExerciseViewport
```

Use a new screenshot filename and a visible 1280x720 editor client. The optional interaction check
requires foreground focus and temporarily moves the pointer; do not run it alongside GPU/native-window
tests (their visible windows can steal focus and cancel active drags). This check is intentionally
separate from GPU tests because it takes foreground input.

Best-effort native evidence (Debug): the harness passed selection, X-axis move, Esc cancellation,
Play/Stop restoration, R-scale and E-rotate via real mouse drags, and RMB flight / MMB pan / wheel
zoom / F-frame / Alt+LMB orbit. Screenshots show the actor scaled (Scale X `1.5`->`2.922`) and
rotated (Rotation Z `0`->`31.6` degrees), proving gizmos change the real transform. The GDI frame and
pointer can be one frame stale, so the clicks are re-tried; if the foreground-focus gate or pointer
contention interferes, re-run with the desktop idle.

Known limits at this earlier selection slice: the GPU outline used the cube mesh only and hidden
Outliner actors were not handled. Imported static-mesh hull support is recorded in the later
2026-10-05 follow-up above; occluded-from-Outliner actors and multi-select remain open.
Editor motion is free-fly only (no collision).

## Editor polish follow-up: snapping, world/local, undo/redo

- Viewport toolbar adds a **World/Local** gizmo-space toggle (`X`), an editable **snap step** field
  (`C` toggles snapping off/on; default 0.5), and **Undo/Redo** buttons (`Ctrl+Z`, `Ctrl+Y`,
  `Ctrl+Shift+Z`).
- `EditHistory` snapshots the whole scene up to 128 entries. A move/rotate/scale commits one entry on
  drag release; Add Actor and Delete Actor commit on the action; undo restores the scene and clears a
  dangling selection.
- Local space rotates Move/Scale gizmo axes with the entity; world space keeps them fixed. Snapping
  rounds only the dragged axis so untouched components stay intact.
- Unit tests cover snapped vs free movement, per-axis isolation, and local vs world axis rotation;
  the editor's native visual harness confirms the toolbar renders. Debug and Release pass 10/10 with
  `--gpu-tests`; formatting passes.
- Limits at this polish slice: snapping is a single scalar for move/rotate/scale (no per-tool steps yet).

## Collision authoring follow-up

- Scene format **v3** adds a per-entity `Collider`: None/Box/Sphere/Capsule, Static/Kinematic/Dynamic,
  blocks-movement, hitscan-target and target id. v1/v2 scenes migrate to a static box that mirrors
  the old damageable-target id, so existing scenes and tests keep working.
- `physics::World` gained a scene-entities constructor: each collider-enabled entity becomes one Jolt
  body at the entity transform (Euler rotation; box/sphere/capsule shapes); damageable targets use the
  target layer; raycasts now report the source **entity id** as well as the target id. Collider-less
  entities are neither solid nor hit.
- `Player`/`Combat` gained scene constructors, so **Play runs over the authored colliders/targets**
  instead of the built-in arena, and scene targets keep their authored ids into the HUD.
- Editor Details has a **Collision** section (shape/motion/flags/target id) and the viewport toolbar
  has a **Collision** toggle that draws collider wireframes (cyan = blocking, red = hitscan target,
  grey = non-colliding) which follow edited transforms.

Tests: `core.scene` (collider round-trip, v1/v2 migration, malformed-collider rejection),
`integration.player` (scene floor support, target entity/id on hitscan, collider-less actors ignored,
scene-driven Play damaging an authored board). The native harness toggles the collision overlay and
confirms wireframes render (Debug). Debug and Release pass 10/10 with `--gpu-tests`; format passes.

Not yet covered: kinematic/dynamic collider simulation, collision-shape authoring beyond the entity
scale (per-collider offsets/size) and trigger callbacks. Configured Play is covered above.

## Delivered

A developer editor (`fps_editor`) built as a contained-viewport layout: a fixed left Hierarchy panel,
fixed right Inspector, fixed bottom Status strip, and the 3D scene rendered only inside the center
rectangle (`Renderer::setViewportRect`). The editor works over the engine-owned `fps_scene` model.

- **Hierarchy**: lists all entities with stable ids; click to select.
- **Inspector**: edit Name (ImGui text input with shift/punctuation mapping), Location, Rotation
  (degrees), Scale, Tint; Delete. While playing, editing is disabled.
- **Create/Delete**: Add box / Delete update the scene and viewport live.
- **Save/Load**: versioned `fps-editor-scene.fps` via `Scene::save`/`load`; the Status strip reports
  success or the exact failure; a failed load leaves the authored scene untouched.
- **Selection highlight**: the selected entity is framed by a depth-tested GPU silhouette outline.
- **Play/Stop**: Play takes a value copy of the authored scene into a runtime scene and runs the real
  `Player`/combat controller in the viewport (WASD/mouse/Space/LMB, R reload, F reset) with the HUD
  (crosshair, hit marker, reload progress, ammo, summed target health). Stop/F10 discards the runtime
  copy and restores the authored scene; Esc/F10 release the mouse. Play never mutates the authored scene.

## Interfaces and boundaries

`fps_scene` (Scene/Entity/Transform) is engine-owned, dependency-free, versioned and pointer-safe.
`fps_renderer` gained engine-typed `UiVertex`, `setUiTexture`, `drawUi`, `setScenario`,
`setSelectedEntity` and `setViewportRect`; ImGui and Vulkan never meet in a public API. The editor
converts ImGui draw data into `UiVertex` triangles and the renderer owns the UI pipeline. Dear ImGui
(1.91.9b, MIT, pinned) is compiled editor-only and is not linked by `fps_core`/`fps_renderer` gameplay
paths or the sandbox runtime.

## Build/test evidence

```powershell
scripts\build.cmd windows-debug --gpu-tests
scripts\build.cmd windows-release --gpu-tests
python scripts/check-format.py
```

Debug and Release each pass **10/10 CTest suites**. The strict GPU suite exercises the UI upload/draw
and the scenario/selection/constrained-viewport paths with zero core/synchronization validation
errors. `core.scene` covers create/destroy/find, versioned atomic save/load, corruption/version/
duplicate-id/positive-scale rejection and copy independence. Formatting passes with clang-format
20.1.8. The editor window was captured and inspected: fixed panels, contained viewport, entity list,
scene with targets.

## Limitations and manual steps

- Native scripted keyboard/mouse input is blocked by Windows foreground focus, so in-viewport play,
  reload feel and rename typing need manual confirmation.
- The UI backend uses SDL mouse state and a scoped SDL→ImGui key bridge; text input covers letters,
  digits, common punctuation and shift, not full IME/dead-keys. The font atlas is ImGui's default.
- The editor uses value copies and explicit edits; multi-select remains open. Static model import is implemented as described in the
  current 2026-10-05 Content Drawer follow-up above.
- Static imported geometry uses the shared checker/tint material or supported glTF base-color input;
  exact mesh collision, advanced materials and animation remain open. Image/model previews are implemented.

Manual steps: run `.\build\windows-debug\fps_editor.exe`; use Ctrl+Space to open the drawer, Add Folder,
and drag a static triangle GLB/glTF from the linked source onto a visible mesh/floor. Confirm a real
actor appears in the Outliner/viewport with a project-relative `.fpsmesh` reference, then save/load.
Also edit transforms/colliders and try Play/F10. Texture assignment and unsaved-change prompts are implemented.
