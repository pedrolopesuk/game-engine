# Current implementation status

## M3 polish audit and implementation — 2026-10-05

The previous M3 implementation already had scene snapshots for toolbar/gizmo/structural edits, per-actor
tint/texture, real GLB/glTF geometry, linked-source browsing and dirty-scene Load/Exit prompts. Missing
polish was Inspector transaction history, common image/material import, thumbnails, and project/scene
document flow. The renamed `SPECIFICATION.md` was read completely and is the source for this final M3
acceptance audit; see `docs/agent/validation-editor-m3.md`.

Inspector edits to Name, Transform, Tint and Collider now form scene-history transactions (one snapshot
per committed interaction, including consecutive edits). Undo/Redo restores actual `Scene` values. A
saved-scene baseline comparison clears `* Unsaved` when undo returns to saved content. Inspector history
and serialized scene comparison are exercised by the native interaction harness.

Images now use the existing resource/import/render path for bounded BMP, PNG and JPEG. PNG/JPEG decode
uses a pinned, private stb_image implementation; glTF import carries one shared opaque base-color factor
and optional external image where supported. Renderer caches remain renderer-owned, project-root keyed,
bounded and synchronous at GPU upload. Asset tiles show asynchronously generated 24×24 image/model
previews; decode/import failures keep status tiles and do not fail the editor.

Versioned `.fpsproj` manifests hold project-relative asset root and startup scene. File actions support
Create/Open Project, Open Scene and Save Scene As; Save As updates startup-scene metadata. Open/Load and
exit preserve Save/Discard/Cancel. Project roots are applied to the asset browser and renderer. Scene
saves now preserve the old document if replacement fails, including Windows existing-file saves.

Final verification recorded after this slice: Debug and Release GPU CTest suites **11/11 each**; native
Inspector transaction, unsaved scene/project, project creation/open, Save As, Open Scene/reload,
Hierarchy, Play tuning, Editor tools and GLTF-model/JPEG-texture drag workflows passed in the tested
configurations. Native asset previews/PNG/JPEG validation and invalid/unsupported diagnostics passed;
GPU image upload had zero validation messages. `SPECIFICATION.md` M3 criteria are mapped below. M4 has
not started.

## Current slice: hierarchy/parenting and configured Play — 2026-10-05

Scene v4 introduced stable parent ids/local transforms; scene v5 added a relative `.fpsmesh`
reference and v6 a texture path, while v1/v2/v3 still load as root entities. The Outliner
is a collapsible tree and Details has a Parent selector. Attach/detach preserves world pose,
parent edits propagate translation/rotation/scale, and deleting a parent detaches surviving children
at their world poses. Reparenting participates in Undo/Redo. Picking, gizmos, framing, collision
overlays, render submission and Play physics consume resolved world transforms. Cycles, missing
parents and unsupported shear fail explicitly; rejected edits retain the original scene.

Play reloads executable-relative `assets/player.cfg` and `assets/weapon.cfg` each session, using
the existing strict loaders. Initialization publishes the runtime only after both configs and the
scene succeed; a failure reports the exact cause in Output Log and leaves editing available. HUD
reload progress uses the loaded duration. Native checks exercise config failure/recovery, changed
ammo on a second session, keep-world parenting, tree rows, Undo/Redo and Play/Stop preservation.

Remaining limitations: non-static glTF features and advanced PBR maps/materials are unsupported;
hierarchy resolution is intended for small scenes and is not cached.
See `validation-editor-m3.md` and ADR 0009 for checks and transform/serialization boundaries.

## Current UI slice: Unreal-inspired workspace

The editor now uses a charcoal theme, installed Segoe UI font (default-font fallback), top
Play/Add/Save/Load toolbar, viewport header, right-hand World Outliner and Details panels, and
bottom scene-operation output/status strips. Controls keep their existing behavior. ImGui command
clip rectangles are respected by CPU triangle clipping; UI sRGB colors are decoded for the sRGB
swapchain. This is a visual/layout pass, not a delivery of docking, gizmos or a content browser.
M3 unsaved-change protection, texture assignment, thumbnails and Inspector-field Undo/Redo were added
in later polish slices. Final M3 certification status is summarized at the end of this document.

Edit-mode viewport interaction provides nearest-surface box picking and a depth-tested GPU silhouette
outline for built-in cubes and imported static meshes. Selection syncs with Outliner/Details; release
commits, Esc/focus loss cancels. Picking and editing are disabled in Play, and frame submission
follows edits so geometry/outline agree. Occlusion of hidden Outliner selections remains a limitation.

Editor camera navigation and transform tools: RMB fly (WASD, Q/E, Shift), MMB pan, wheel zoom,
Alt+LMB orbit, F frame; W/E/R select Move/Rotate/Scale with world-axis arrows, world-axis rotation
rings and local-axis scale boxes (Shift = uniform). Rotation is a real transform: `core::Mat4
modelMatrix` takes Euler radians and `Entity` carries `rotation`; the scene format is version 2
(version 1 still loads). Rotation/scale gizmos and navigation are covered by `core.scene` unit tests;
the native harness confirms move/rotate/scale drags, Esc cancel, Play/Stop, flight/pan/zoom/orbit/frame.
## Editor polish: snapping, world/local, undo/redo

The viewport toolbar now has a **World/Local** toggle (`X`), an editable **snap step** (`.5` m default,
`C` toggles it off/on; rotation snaps to the same step in radians, scale snaps to the step), and
**Undo/Redo** buttons (`Ctrl+Z` / `Ctrl+Y`, `Ctrl+Shift+Z`). `EditHistory` keeps a 128-deep
snapshot stack of the whole scene; moves/rotates/scales commit one entry on drag release, and
Add/Delete commit on the action. `Local` rotates Move/Scale gizmo axes with the entity while `World`
keeps them fixed. Snapping and local-axis math are unit-tested; toolbar renders and the editor passes
its native visual check. Debug and Release pass 10/10 with `--gpu-tests`; formatting passes.

Still open: gizmo snapping typed per axis.

## Physics/collision authoring + scene-driven Play

Scene format v3 adds a per-entity `Collider` (None/Box/Sphere/Capsule, Static/Kinematic/Dynamic,
blocks-movement, hitscan-target, target id) with save/load and version-1/2 migration. `physics::World`
gained a scene-entities constructor: each collider-enabled entity becomes one Jolt body placed at
the entity transform (Euler rotation, box/sphere/capsule shapes), damageable targets use the target
layer, and raycasts report both the target id and the source entity id. `Player` and `Combat` gained
scene constructors so **Play runs over the authored colliders/targets**, not the hardcoded arena;
scene targets keep their authored ids to the HUD. The editor Details panel exposes a Collision
section, and a viewport toolbar toggle draws collider wireframes (cyan = blocking, red = target,
grey = non-colliding) that follow edited transforms.

`core.scene` covers collider round-trip, v1/v2 migration and collider rejection; `integration.player`
covers scene-authored bodies (floor support, target entity/id on hitscan, collider-less actors
ignored) and scene-driven Play hitting authored boards. The native harness toggles the collision
overlay and confirms wireframes are drawn (Debug). Debug and Release pass 10/10 with `--gpu-tests`;
formatting passes. Kinematic/dynamic colliders are authored and built but not yet exercised by a
gameplay test. The configured Play follow-up above replaces default-only tuning.

## M0 scope

Implemented: CMake/Ninja Debug and Release presets, MSVC bootstrap, pinned logging dependency,
strict project warnings, formatter configuration/check command, Git ignore policy, core-only
startup/shutdown executable, validated CLI, CTest unit/process integration tests, and Windows CI
configuration with test/artifact collection.

Local verification results are recorded in `docs/agent/validation-m0.md` after checks run.
Remote CI execution requires a GitHub repository and push; adding workflow YAML is not a
claim that a hosted run has passed. No commit or remote is created automatically.

## Current slice: SDL3 application shell

SDL3 3.2.28 is pinned and statically linked behind `fps_platform`. Default launches open a
resizable native window and run until close/quit; `--frames N` bounds test launches. Window
events include resize, focus, minimize/restore and close. CTest adds dummy-video lifecycle/event
coverage and bad-driver startup failure. An opt-in native desktop smoke test verifies persistence,
resize/minimize/restore and user-style close. `fps_application` combines core/platform; core-only
tests do not need SDL initialization. See `validation-window-shell.md` for recorded results.

## Current slice: timing and action input

Engine-owned actions now track held/pressed/released state; CLI `--bind action=button` provides
validated initial overrides. Window events translate keyboard/buttons and captured relative motion.
Tab toggles capture, Esc releases it, and focus loss/minimize clears input and releases capture.
Core timing uses a steady clock and a 120-sample rolling history with real versus 250 ms-clamped
deltas; live title diagnostics show timing/input state. Task 6 below adds fixed-step simulation.
The build launcher now checks all nonzero tool exit codes, including negative linker failures.
See `validation-input-timing.md` for verified checks and remaining manual steps.

## Current slice: Vulkan bootstrap

Default launches present a blue clear frame using a real Vulkan render pass. Backend owns
instance/device/swapchain, two synchronized frame slots, per-image presentation semaphores,
image views/framebuffers and command resources. Resize/out-of-date recreates safely; minimized
and zero-sized windows skip rendering. GPU resources finish/destroy before the SDL window.
Vulkan-Headers 1.3.296 is pinned; runtime functions load through SDL from the installed driver.
Optional Khronos core/synchronization validation is enabled when available. `--require-validation`
is strict; `--no-render` explicitly selects the SDL-only shell and is used in headless tests.

The owner approved Vulkan SDK 1.3.296.0 installation for validation. Debug/Release with
`--gpu-tests` passed 6/6 CTest suites in both Debug and Release, including real GPU failure/recovery
checks. Screenshot inspection confirmed a uniform blue 1280×720 image. See
`validation-vulkan-bootstrap.md` for exact checks, failure paths and limitations.

## Current slice: mesh and camera

Task 5 now renders an original 24-vertex/36-index cube mesh reused for a floor and five objects.
GLSL vertex/fragment shaders provide directional plus ambient lighting, pushed MVP/tint data and
a real graphics pipeline. Each swapchain image owns its depth image/memory/view. Depth ordering,
resize/recreation, camera projection and preview controls are tested. WASD/Shift translate the
camera; captured mouse changes yaw/pitch. This original preview translation is replaced by Task 6 below.

`glslc` from SDK 1.3.296.0 is now a build-time requirement, installed in CI at that pin. Generated
SPIR-V lives executable-relatively in `shaders`; runtime has actionable file validation. Debug and
Release pass 7/7 tests, including strict synchronization checks and missing/invalid shader recovery.
Scene/depth screenshots were inspected; native W/capture/focus/resize controls passed. See
`validation-mesh-camera.md` for exact facts and limitations.

## Current slice: M1 material/texture capability

Completed locally: versioned original checker source builds a BMP, bounded/root-confined SDL import
returns engine-owned RGBA8, and Vulkan stages/copies/barriers a real sRGB texture. One shared material
descriptor serves six tinted/UV-tiled draws; startup upload is not repeated per frame or resize.
No dependency pin changed. Runtime needs both `assets` and `shaders` beside the EXE.

Debug/Release pass 8/8 CTest suites, including image bounds/pixels/path/failure checks and strict
GPU texture/resize/partial-init recovery. The 1280×720 screenshot was inspected; visible checker
contrast, depth ordering and zero synchronization errors/warnings passed. Native movement/capture/
focus/resize also passed. See `validation-material-texture.md` and ADR 0006 for evidence/limits.
The owner also confirmed the prior mesh/camera slice working before this texture task.

## M1 local delivery complete

All M1 deliveries and local exit checks now have actual consumers and passing evidence. Hosted
CI and other hardware remain unverified; this does not claim full renderer/resource-system scope
or a distributable product. General mesh/image import, cache/reload, debug geometry/shadows and
scene serialization remain later capabilities.

The owner confirmed the material/texture scene working before Task 6 began.

## Current slice: M2 / Task 6 physics and player

Implemented: reviewed/pinned Jolt 5.3.0, engine-owned World PImpl, shared original arena data for
rendering and ten static collision boxes, standing virtual capsule, gravity/jump/grounding, 60 Hz
fixed ticks with bounded catch-up, interpolated eye camera, yaw-relative normalized walk/sprint,
press-command buffering/focus cancellation and F reset. Version-1 runtime player.cfg provides
validated speed/jump/gravity/sensitivity/inversion tuning. Project composition moved out of core
source so the core library remains independent of gameplay/physics. Formatting now covers gameplay.

Debug/Release pass 9/9 CTest suites. Actual Jolt tests cover floor/wall/landing/no air jump, identical
physical state at 30/60/120/144 render Hz, focus/reset/commands/look and invalid data. Strict GPU
tests remain clean, including corrupt/future/non-finite player tuning recovery. A 1280×720 enclosed
arena screenshot from the player eye was inspected; texture/depth/core/synchronization passed.
See `validation-physics-player.md` and ADR 0007 for exact evidence and dependency/build review.

**Open acceptance:** native input automation stops at the unchanged Windows foreground-focus gate;
it has not passed for the physics slice. Owner manual walking/collision/jump/reset/feel confirmation
is required before marking Task 6 fully accepted or starting combat. No production focus bypass or
global OS policy change was introduced to hide this restriction.

After that confirmation, Task 7 combat was implemented (see below). Full M2, physics debug
drawing/raycast API/dynamics, scene/editor workflows and multiplayer are not complete. No M3 editor
work before the playable M2 loop is stable.

## Current slice: M2 / Task 7 hitscan combat

Implemented: versioned `assets/weapon.cfg` (damage/interval/magazine/reserve/reload/range), Jolt
raycast that returns world-vs-target hits, three target boards sharing one arena source for render
and collision, per-hit damage with single-death idempotence, simulation-time cadence, ammo, manual
and empty-triggered reload, a real crosshair/hit-marker overlay pipeline and target tint feedback.
`Combat` ticks inside the same 60 Hz fixed step as movement; frame-rate never drives cadence.

Debug/Release pass 9/9 CTest suites. `integration.player` uses actual Jolt raycasts to prove
one-shot one-hit, sustained-fire kill exactly once, ammo/reload math, world-geometry blocking and
invalid weapon config rejection/recovery. Strict GPU lifecycle tests still pass and the 1280×720
player-eye capture was inspected: crosshair, three targets, texture/depth and clean synchronization.
See `validation-hitscan-combat.md` and ADR 0008.

Owner confirmed movement and combat/reload manually; scripted native input remains blocked by the
Windows foreground-focus gate. A compact original bitmap-digit HUD now draws ammo `mag/reserve` and
summed target health, with crosshair/hit/reload feedback. See `validation-m2-signoff.md`: the contract
M2 exit criteria and first-sprint Task 8 acceptance are satisfied and M2 is the reference project.

## M3 slice (a): engine-owned scene model + versioned save/load

`fps_scene` provides stable-id `Scene`/`Entity`/`Transform` values (no serialized pointers), explicit
create/destroy/find, and a version-1 `fps-scene` text format with atomic temp-then-rename save,
strict version/field/range validation and corrupt/unknown-version rejection. `Scene::defaultArena()`
expresses the concrete floor/objects/walls/targets as editable entities, and startup performs a real
save→load→log round-trip consumer. Debug/Release pass 10/10 CTest suites (new `core.scene`). Driving
render/physics from the loaded scene, and the ImGui editor shell, are the next slices.

## M3 slice (b): editor shell + ImGui

Dear ImGui 1.91.9b (MIT, pinned) is admitted as a private editor-only library compiling core only
(no SDL/Vulkan backend). The renderer gained a real Vulkan UI pipeline (`ui.vert`/`ui.frag`, RGBA
straight-alpha blend, per-frame dynamic vertex/index buffers, sampled atlas) exposed as engine-typed
`UiVertex` + `setUiTexture`/`drawUi`, so ImGui and Vulkan never meet in the public API. A new
`fps_editor` executable shows a Hierarchy and Inspector over `fps_scene`, with mouse-driven selection,
position/scale/tint editing, Add box, Delete and Save. Debug/Release build; the strict GPU suite
exercises the UI upload/draw path with zero validation errors (10/10 with `--gpu-tests`).

Panels use fixed Once positions (Hierarchy left, Inspector right) and the editor camera frames the
arena. A captured editor window was inspected: both panels, all 13 entities, Add box/Save and the
scene with red targets render correctly; text is crisp. (`tests/integration/editor-visual-test.ps1`.)
A zero-DeltaTime ImGui assert found on first run was fixed with sub-millisecond timing. The renderer
gained `setScenario` so the viewport draws the editable `Scene` entities each frame (empty restores
the built-in confirm-scene), and the editor camera now sits inside the arena: dragging Position/
Scale/Tint/Add/Delete updates the viewport live.

**Play now runs the real first-person game inside the viewport** (slice c2): Play instantiates the
`Player`/combat controller over a value copy of the authored scene; the eye camera drives the
viewport, WASD/mouse/Space/LMB map through the shared `InputState`, mouse capture engages, and the
HUD (crosshair/ammo/hit, target tints) shows. Stop discards the runtime copy + controller and
restores the authored scene; editing/Add/Delete/Save stay disabled during play. `Window::setKeySink`
exposes raw SDL key transitions for future ImGui text input. Remaining slice (c3): drive ImGui
text/keyboard input (entity rename) and target selection tweaks. The editor is now a contained-viewport
layout (toolbar left, inspector right, status bottom) and `Renderer::setViewportRect` confines the 3D
scene to the center rectangle, so panels frame the game like a typical engine editor. Viewport
click-to-capture was clarified: capture is engaged by clicking the viewport and held until Esc, rather
than fighting the cursor every frame.

## M3 slice (d): selection highlight, in-UI save/load, docs

The editor highlights the selected entity in the viewport via `Renderer::setSelectedEntity`, offers
Save/Load to a versioned scene file with in-panel success/failure messages (a failed load leaves the
authored scene untouched), and the strict GPU suite now covers the scenario/selection/constrained-
viewport path with zero validation errors. Play/Stop, the contained viewport, auto-capture, HUD
containment, reload progress, fixed non-collapsible panels, F10/Esc exit and ImGui keyboard text
input (entity rename) are all working.

## M3 local status and next

M3 now includes hierarchy, selection/transforms, entity/collider editing, transactional Inspector
Undo/Redo, scene/project Save/Open, linked-source Content Drawer, static GLB/glTF and BMP/PNG/JPEG
image/material import, cached image/model thumbnails, isolated Play, and Save/Discard/Cancel
protection. M3 acceptance in `SPECIFICATION.md` §11.3 and relevant §6.4/§6.5/§8.1–§8.3 criteria passed
in local unit/integration/native runs. Unsupported animation/advanced materials/multi-select remain
documented scope limits. The editor remains a developer tool; Dear ImGui is editor-only.

## Editor UI visual-system pass (closed 2026-10-06)

Editor-only visual redesign and stabilization: shared style system (`editor-style.hpp`), native Win32
menu (`native-menu.hpp`), Fluent system icons, whole-pixel layout, redesigned Outliner/Inspector/
Content Drawer. Final verification: Debug and Release builds, CTest 10/10 each, native GUI harness
9/9 modes on Debug and 9/9 on Release, clang-format and `git diff --check` pass. Renderer, physics
and gameplay are unchanged. Details and intentional limits: `docs/agent/validation-editor-ui-visual.md`.

## Roadmap after this slice

- **M3 closeout:** complete and locally certified against `SPECIFICATION.md`; no M4 work has started.
- **M4 — AI development loop:** plans, reviewable patches, build/test execution, diagnostics and
  rollback. No provider is required by runtime.
- **M5 — Content/gameplay foundations:** asset pipeline, materials, animation/audio proof-of-concepts,
  configurable weapons, prefabs, bots/navigation and packaged sandbox.
- **M6 — Multiplayer vertical slice:** dedicated server, authoritative combat, replication,
  interpolation/prediction and latency/loss/disconnect tests.
- **M7–M8:** advanced rendering/content/streaming, profiling, deployment, operations and production
  readiness. See the contract for complete deliverables/exit criteria.
