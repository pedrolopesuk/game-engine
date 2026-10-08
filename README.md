# FPS Engine

A Windows-first, C++20, AI-assisted FPS engine built in small, tested vertical slices.
The authoritative roadmap is [the implementation contract](SPECIFICATION.md).

## Current capability: Starter FPS and scene editor

`fps_sandbox` launches the project-backed FPS starter. Its authored `.fpsproj` opens
`scenes/starter_arena.fps`, whose light grid floor, low perimeter, raised platform, ramp, stairs,
cover, target row, Kenney crates and dynamic practice cubes are Scene instances of
ResourceManager-backed GameObjectBlueprints. Static GLB props resolve directly through ResourceManager.
The project includes an original three-joint banner Blueprint with a looping `wave` clip; it animates
during runtime/editor Play and pauses with the session. Space
starts; WASD/mouse move and look; LMB fires; R
reloads; P pauses/resumes; F restarts; Q returns to the start screen. A player who falls beyond the
arena dies and can restart. Rifle A and Rifle B share `Combat` and load from distinct `.fpsobj` assets;
select one with `--weapon rifle-a` or `--weapon rifle-b`. The HUD shows the crosshair, player/target
health, ammo and reload/hit feedback. Starter audio adds a real one-shot firing sound and an authored
looping positional signal; both use the project ResourceManager and follow Play/Pause/Stop.

The editor remains a separate tool with project/scene operations, Outliner/Inspector, transform tools,
Content Drawer, Blueprint authoring and isolated Play/Pause/Stop. Open
`projects/fps-sandbox/starter.fpsproj` through **File > Open Project...** to edit the starter content;
save and play the same authored scene through the existing workflow. The sandbox project is copied
beside build executables for local running; this is not M4.8 packaging. Milestone evidence and known
limits are recorded in `docs/agent/status.md`.

## Build and test on Windows x64

1. Install Visual Studio Build Tools 2022 (17.10+) or 2026 with **Desktop development with C++**,
   a Windows SDK, and **C++ CMake tools for Windows** (includes CMake and Ninja).
2. Install Git and Python 3.10+; make both available on `PATH`.
   Install Vulkan SDK **1.3.296.0** for the `glslc` shader compiler:

   ```powershell
   winget install --id KhronosGroup.VulkanSDK --exact --version 1.3.296.0 --source winget
   ```
3. From the checkout root in PowerShell or Command Prompt, run:

   ```powershell
   .\scripts\build.cmd windows-debug
   ```

The script locates MSVC through `vswhere`, initializes the x64 compiler environment, then
configures, builds and runs CTest. First configure needs explicit network access to GitHub to
fetch the pinned spdlog, SDL3, Vulkan-Headers, Jolt and miniaudio sources. Builds require `glslc` to compile
the project-authored scene shaders; CI installs the pinned SDK too. No model provider or credentials
are required. Runtime needs no compiler/SDK, but keep the generated `shaders` and `assets` directories beside
the executable. Normal launches need an interactive desktop,
a Vulkan driver loader and a Vulkan 1.1 GPU with graphics/presentation/swapchain support.
Default CTest uses SDL dummy video and explicit `--no-render` for process/platform tests; this mode
also disables audio device acquisition.
Source dependencies are cached under `build/<preset>/_deps`; subsequent builds reuse them.
Do not use offline/disconnected dependency mode until the pinned sources have been populated.

For an optimized build: `.\scripts\build.cmd windows-release`.
From an already initialized x64 developer shell with CMake/Ninja on `PATH`, equivalent commands are:

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug
```

## Run

```powershell
.\build\windows-debug\fps_sandbox.exe
.\build\windows-debug\fps_sandbox.exe --weapon rifle-b
.\build\windows-debug\fps_sandbox.exe --help
.\build\windows-debug\fps_sandbox.exe --log-file "build\session.log"
.\build\windows-debug\fps_sandbox.exe --frames 3
.\build\windows-debug\fps_sandbox.exe --require-validation --frames 120
.\build\windows-debug\fps_sandbox.exe --no-render
```

Default launches show the FPS Starter arena and stay open. Press **Space** to start, **P** to pause or
resume, **F** to restart, and **Q** to return to the start screen. Use the window's **X** or **Alt+F4**
to quit. `--frames N` is an
optional bounded test/demo mode (1–1,000,000 loop iterations), not a rendered-frame benchmark.
Rendering failures stop startup with useful errors; there is no automatic SDL-only fallback.
`--no-render` explicitly selects the old shell for headless tests. It cannot be combined with
`--require-validation`.
The log file is optional and append-only. Its parent directory must exist. Exit codes:
`0` success, `1` service/logging failure, `2` invalid arguments. Invalid/duplicate arguments
are rejected even when `--help` is present. Help takes precedence over version when both are given.
No configuration-file format has been introduced yet. An SDL initialization/window failure
reports the platform operation and returns code 1, rather than silently exiting successfully.

For a repeatable native input/desktop smoke check (requires foreground focus):

```powershell
python tests/integration/native-window-test.py build/windows-debug/fps_sandbox.exe
```

This opt-in check posts W/Space/F/Tab/Esc input to the test window, checks physical object collision,
jump/landing/airborne rejection/reset and capture/focus reset, and
verifies live title-bar diagnostics. Run it from a foreground interactive terminal; Windows may
deny focus to background automation. It is separate from headless CTest. Human visual/controller
checks remain required as rendering/gameplay expands.

## Input and timing controls

Default action bindings are physical **W/A/S/D**, **Space** (start/jump), **Left Shift** (sprint),
**F** (restart), **P** (pause/resume), **Q** (return to start), **Left Mouse** (fire intent), and **R**
(reload intent). WASD walks at 4 m/s and Left Shift
makes it 8 m/s; diagonal movement is normalized and follows camera yaw. Space jumps only from
ground; airborne presses are consumed and held Space never auto-bounces. Fire/reload remain pending.
Press **Tab** to toggle relative mouse capture and **Esc**
to release it. Losing focus
or minimizing releases capture and clears held actions; focus regain never restores stale input.

Bindings can be changed without recompilation, for example:

```powershell
.\build\windows-debug\fps_sandbox.exe --bind move-forward=f --bind fire=mouse-right
```

Repeat `--bind` for different actions; duplicate overrides for the same action are rejected.
Actions: `move-forward`, `move-back`, `move-left`, `move-right`, `jump`, `sprint`, `fire`, `reload`,
`reset`, `pause`, `return-to-menu`.
Buttons: `a`..`z`, `space`, `left-shift`, `left-ctrl`, `mouse-left`, `mouse-right`, `mouse-middle`.
Multiple actions may intentionally share a key. Tab/Esc remain reserved shell controls.

The title reports real loop delta, rolling average milliseconds/FPS, movement intent, fire state,
relative mouse counts, capture, presented frames, ten scene draws and camera X/Z position, plus
player feet, vertical velocity, grounded state and simulation ticks. FPS is the application loop rate,
not a GPU timestamp measurement. Vulkan presentation uses FIFO; only skipped/no-render loops idle.
The monotonic clock is independent of wall-clock changes. Diagnostics retain full stall deltas;
the simulation-facing delta is clamped to 250 ms. Physics uses a 60 Hz accumulator with at most
eight catch-up ticks per frame; excess whole ticks are dropped and logged, not run with a larger dt.
Camera feet are interpolated; mouse counts are consumed once per render iteration without dt scaling.
Focus loss clears pending jump/reset as well as held movement; gravity continues with zero movement intent.

### Player tuning

Version-1 `assets/player.cfg` sets `speed` (0.1..10 m/s), `sprint-speed` (speed..20), `jump-speed`
(1..10 m/s), `gravity` (1..50 m/s²), `sensitivity` (0.0001..0.02 radians/count), and `invert-look` (0/1).
All fields including `version=1` are required. Duplicate/unknown fields, unknown versions, invalid/
non-finite/range errors or files over 4096 bytes fail with asset correction guidance. It is bounded
read-only startup loading, not hot reload or scene serialization. Edit the source at
`projects/fps-sandbox/assets/player.cfg` and rebuild to copy it; no C++ recompilation is needed for
tuning changes. Alternatively edit the generated build asset and relaunch for a local experiment.
The standing capsule is 1.8 m tall, radius 0.3 m; eye height is 1.6 m; spawn feet are (0,0,3).
Movement uses immediate velocity response on ground/in air. Crouch, stair climbing and moving platforms
are deferred. F clears velocity/look and resets to spawn; leaving the arena and falling below -20 m
also triggers a reset. This is a single-player test controller, not network-authoritative gameplay.

Close the running engine before rebuilding: Windows locks the executable while it is open.

## Vulkan GPU and visual checks

Khronos validation is enabled automatically when its layer/debug extension is available;
synchronization validation is also enabled when the validation-feature extension is available.
Otherwise a clear warning identifies the missing tooling. `--require-validation` makes missing
validation a startup error. The strict GPU acceptance test requires synchronization validation too.

The SDK used for shader compilation also provides optional validation layers. It remains
development tooling, not a packaged runtime requirement:

```powershell
winget install --id KhronosGroup.VulkanSDK --exact --version 1.3.296.0 --source winget
.\scripts\build.cmd windows-debug --gpu-tests
.\scripts\build.cmd windows-release --gpu-tests
```

`--gpu-tests` adds strict `integration.renderer` and `integration.renderer-failures` to CTest,
exercising real textured draws, native resize/minimize/restore, two renderer initialization/shutdown
cycles, missing validation/loader failure paths and recovery. They also verify one shared texture
upload across frames/resize and missing/corrupt texture failure/recovery. Plain build commands
leave GPU acceptance out of CTest, so hosted/headless builds do not pretend to validate a GPU.
The test executable is also callable directly:

```powershell
.\build\windows-debug\fps_renderer_tests.exe --require-validation
```

For a real starter-arena screenshot/shutdown check, choose an existing writable directory and a **new**
output filename. The script opens its own test window, briefly uncovers it without keyboard focus,
captures the project-backed arena, checks the center target, sampled checker contrast, green floor and
blue background, then closes it and checks clean synchronization logs:

```powershell
powershell -NoProfile -File tests/integration/renderer-visual-test.ps1 -Executable build/windows-debug/fps_sandbox.exe -ImagePath build/vulkan-scene.png
```

Manual check: launch normally; confirm the authored cover, targets, checker floor and blue background;
press Space, move/look/shoot/reload, then verify pause, restart, return-to-start and quit. The native
window check exercises the authored cover collision and menu controls. Strict renderer tests continue
to cover Vulkan validation, frame lifecycle, resize and resource recovery.

Shaders are compiled with `--target-env=vulkan1.1 -Werror` into `build/<preset>/shaders`.
Compiler diagnostics are build failures. Startup rejects missing/misaligned/oversized/invalid-magic
SPIR-V with a rebuild action. Do not copy only the EXE when testing outside its build directory.

## Original texture and material

`projects/fps-sandbox/assets/checker.json` is version-1, project-authored pattern data. The build's
`fps_assets` target converts it deterministically into `build/<preset>/assets/checker.bmp`, using
`scripts/build-checker.py`. Edit its two RGB colors/cell size, then rebuild to change the texture.
Unknown source versions fail instead of being interpreted or rewritten. Generated BMP/SPIR-V stays
in ignored build output; CI artifacts include both runtime folders.

`fps_resources` uses SDL's BMP decoder plus the pinned `stb_image` PNG/JPEG decoder and returns owned,
top-down RGBA8 pixels; decoder types stay private. Startup loads the generated uncompressed BMP inside
the executable's `assets` root, with a 16 MiB file limit and 2048×2048 decode limit. Missing, corrupt,
unsupported or escaped paths fail with rebuild/path guidance. The GPU uploads once to a device-local
sRGB image, binds one shared sampled-texture descriptor and applies per-draw tint plus world-space
triplanar UVs. Kenney prototype grid tiles span eight world meters so their eight subdivisions read at
about one meter on floors, walls and differently scaled boxes. Resize preserves the texture/material.

This is the working M1 material/texture path, not a PBR renderer. It uses nearest sampling, one mip
level and opaque materials. The M3 Content Drawer imports bounded BMP/PNG/JPEG to project-owned
content-addressed files and assigns them to actors through the same renderer material/texture path.
Static triangle GLB/glTF geometry is imported by the editor's M3 model workflow below.

## Starter weapons and targets

`projects/fps-sandbox/assets/gameobjects/rifle-a.fpsobj` and `rifle-b.fpsobj` are version-1
GameObjectBlueprint resources with typed `WeaponComponent` data: identity, hitscan mode, damage, fire
interval, magazine, reserve, reload duration and range. Both feed the same `Combat` implementation.
`--weapon rifle-a|rifle-b` chooses the starter definition at launch. The previous
`assets/test-rifle.fpsobj` and `assets/weapon.cfg` remain for existing compatibility/testing flows.
Fire cadence, ammo
and reload are advanced on the same fixed 60 Hz ticks as movement, so they never depend on render
rate. **LMB** fires while held, **R** reloads (also automatic when firing an empty magazine). Shots
are Jolt raycasts: the nearest hit wins, so world geometry blocks a target behind it. Each target
has 100 health; a valid hit applies damage once and a destroyed target stays down. Emptying a
magazine always starts an automatic reload from reserve; a finished reload is ready immediately
with no leftover cooldown, and the crosshair shows a reload progress bar (amber when out of ammo).
Three elevated red target boards are original arena data. This is a local single-player weapon
only; spread/recoil, weapon switching and networked authority are deferred.

## Format check

Install the pinned developer-only LLVM formatter from PyPI, then check the source:

```powershell
python -m pip install clang-format==20.1.8
python scripts/check-format.py
```

The script checks C++ source against `.clang-format` without changing files. Python syntax
and integration behavior are checked by CTest; CMake is checked by configure/build.

## Reference development environment

Verified on Windows build 26200.9457, x64; Visual Studio Build Tools 2026 18.7.1;
MSVC 19.51.36248.0; CMake 4.3.1-msvc1; Ninja 1.13.2; Python 3.14.
GPU verification: NVIDIA GeForce RTX 5070, Windows driver 32.0.16.1664, Vulkan SDK 1.3.296.0,
1280×720 3D scene with core and synchronization validation enabled. This is a correctness
check, not a visual-fidelity benchmark or a performance guarantee.
CI uses `windows-2025` and the installed x64 MSVC toolchain. Build output records actual
compiler versions. No production performance guarantee is made by this bootstrap.

## Editor (M3)

`fps_editor` is a developer editor built on the same renderer and scene model:

```powershell
.\build\windows-debug\fps_editor.exe
```

Layout: a professional native dark workspace with File/Edit/View/Play/Tools/Help menus, compact
toolbars, a narrow tool rail, a dominant 3D viewport, Outliner and Inspector stacked on the right,
and a resizable Content Drawer/Output Log/Console/Diagnostics dock above the status bar. Click an actor
in the Outliner or directly in the viewport to select (outlined). In Edit mode, `W`/`E`/`R` switch
the Move / Rotate / Scale gizmo: drag the axis arrows, rotation rings or scale boxes; release to
commit or Esc to cancel. Navigate with RMB+WASD (fly), MMB (pan), wheel (zoom), Alt+LMB (orbit) and
`F` (frame selection). Click empty space to clear selection. Edit Name/Location/Rotation/Scale/Tint,
Add Actor, Delete Actor,
and Save/Load a versioned scene file. **Play** runs the real first-person controller and Blueprint
animation components in the viewport
(WASD/mouse/Space/LMB, R reload, F reset) over a runtime copy; **Stop**/**F10** restores the authored
scene and **Esc**/**F10** release the mouse. The editor uses Dear ImGui (editor-only dependency; see
`LICENSES.md`) and never links it into the game runtime. Builds require the same pinned toolchain
plus the ImGui fetch. See `docs/agent/validation-editor-ui-visual.md` for the UI pass verification.

The Outliner shows a collapsible parent/child tree. Set **Details > Parent** to attach an actor while
keeping its world pose; **None (root)** detaches. Details transforms are local; viewport gizmos use
world poses. Children inherit parent translation/rotation/scale. Deleting a parent keeps its children
at their world poses. Scene v4 saves parent ids; v1–v3 remain readable. Unsupported shear from rotated
children under nonuniform parent scales is rejected with an Output Log message.

**X** toggles World/Local gizmos, **C** toggles snapping, and the viewport field edits snap size.
Undo/Redo (`Ctrl+Z`/`Ctrl+Y`, toolbar buttons) covers inspector edit transactions, gizmo drags,
parent changes and Add/Delete. Inspector drags commit once on release; returning exactly to the saved
scene clears `* Unsaved`.
Play reloads `assets/player.cfg` and resolves `assets/test-rifle.fpsobj` through ResourceManager every
session, including HUD reload timing. Missing/invalid data rejects Play with an actionable error;
repair the source asset and retry. Edit Blueprint data and start another Play session to test changed
weapon values without recompiling gameplay. `weapon.cfg` remains a version-1 compatibility input,
not the sandbox runtime definition.
**File...** opens project/scene actions. Use **Create Project... / Open Project...**, **Open Scene...**,
and **Save Scene As...** (shortcuts Ctrl+O, Ctrl+Shift+O, Ctrl+Shift+S; Ctrl+Shift+N creates a project).
Versioned `.fpsproj` files
store project-relative asset-root/startup-scene paths. Scene Open, project switch and exit preserve
Save/Discard/Cancel protection. **Content Drawer** (toolbar/footer or **Ctrl+Space**) opens an
Unreal-style bottom panel over the active project's asset root: folders left, asset tiles center, details right.
The viewport resizes above it. Search paths, Refresh the list, and Validate one file or Validate All.
BMP/PNG/JPEG images, player/weapon compatibility tuning, `.fpsobj` game objects and `.fps` scenes use
their real loaders; corrupt/missing files report errors, and formats without an importer are marked
Unsupported. Repair a file and Validate again. Right-click a source folder to unlink it. Drag a
supported triangle GLB/glTF from the drawer onto the viewport to cook it under `assets/imports/` and
place a selectable mesh actor at the nearest visible surface. The authored scene stores only its
project-relative `.fpsmesh` reference, so unlinking the source folder does not break the scene.
Drag a BMP/PNG/JPEG tile onto a visible mesh actor to copy it into `assets/imports/` and assign its
texture. glTF import also carries one shared external base-color texture and factor when supported;
the actor remains editable through the existing texture/tint material UI. Tiles asynchronously cache
24×24 image/model previews. Dirty scenes show `* Unsaved`; opening a scene/project or closing the editor
prompts **Save / Discard / Cancel**. Play/Stop does not alter authored state.

Current importer limits: triangle GLB/glTF; one shared opaque base-color material with optional external
BMP/PNG/JPEG; no embedded glTF images, multiple materials, texture transforms, normal/emissive maps,
or non-default metallic/roughness. Skeletal imports support one skinned mesh/skin, `JOINTS_0` and
`WEIGHTS_0` with up to four influences, up to 256 retained hierarchy joints, and named LINEAR/STEP
translation/rotation/scale clips. Additional influence sets, mixed/multiple skinned meshes, sparse or
compressed accessors, morph animation, cubic-spline interpolation and exact triangle collision remain
unsupported and fail explicitly. GIF/TIFF/WebP remain unsupported.

### Animation foundation (M4.4)

`ResourceKind::Mesh` carries the skeleton, skin binding and named clips as typed data. Cooked
`.fpsmesh` v2 stores this bounded metadata; v1 static meshes remain readable. The Content Drawer uses
the existing cgltf path to import skeletal GLB/glTF into project-owned assets. One closed typed
`AnimationComponent` on a GameObjectBlueprint selects a clip, speed and loop policy. The editor
Blueprint Inspector shows joint/clip metadata and lets you select a clip; the instance Inspector shows
the inherited clip. During editor Play and the starter game's Space-to-start runtime, playback uses
explicit delta time and per-entity transient time. Pause freezes it; Stop discards runtime playback.
The first implementation CPU-skins vertices and reuses the existing Vulkan vertex/index path; GPU
skinning and timelines/graphs are not included.

Regenerate the original starter banner asset with:

```powershell
python scripts/build-animated-flag.py
```

`projects/fps-sandbox/assets/gameobjects/animated-flag.fpsobj` references the cooked mesh and `wave`
clip. `editor.assets`, `gameplay.animation`, `integration.starter-project` and strict renderer GPU tests
cover parsing, compatibility, playback, deformation and draw submission.

### Audio foundation (M4.5)

`ResourceKind::Audio` loads project-relative `audio://` resources into immutable decoded PCM16 mono
clips. Only uncompressed RIFF/WAVE is supported; source files are limited to 16 MiB, duration to 30 s,
and sample rate to 8–192 kHz. Invalid format/channel/path/bounds return ResourceManager diagnostics.
The AudioSystem uses a private statically linked miniaudio 0.11.22 backend, a 32-voice pool,
generation-checked handles, per-voice/master gain, loop/stop/pause/resume/completion, inverse-distance
attenuation and basic stereo pan. It remains safe when device output is disabled/unavailable; offline
tests do not open a device. Dependency admission and engine boundaries are documented in
[`docs/architecture/audio.md`](docs/architecture/audio.md), ADR 0015 and `LICENSES.md`.

The original project-generated `audio/rifle-shot.wav` is requested from actual combat shot events.
`gameobjects/signal-emitter.fpsobj` authors the 1–18 m looping positional signal at scene position
`(5,0,0)`. Content Drawer audio validation shows sample rate, frame count and duration; the Blueprint
Inspector exposes Audio Resource, Gain, Loop and spatial min/max distance. Generate the original
assets deterministically with `python scripts/build-audio-assets.py`.

Automated/offline tests verify decoding, resource lifecycle, state controls, voice bounds, stale
handles, spatial math and starter integration without a physical output device. Manual audible
verification is still required to confirm the shot, positional loop, Stop and distance falloff; a
successful build is not evidence of audible output. Manual steps: launch `fps_sandbox.exe`, press
Space, click LMB and confirm the short firing sound; move toward and away from the invisible signal
source at `(5,0,0)` and compare its looping level; press P to pause/resume and Q to return to the start
screen, which stops playback.

M4.1 Content Drawer details also show project-scoped resource IDs, source/imported origin, explicit
state, provenance/dependencies, and importer diagnostics. **Reload Resource** forces a synchronous
reload through the same manager used by renderer uploads. See `docs/architecture/resources.md`.

M4.2 adds versioned `.fpsobj` Game Object resources composed from typed mesh, collider and weapon
components. Scene entities retain their own Transform and identity; Blueprint defaults and sparse typed
instance overrides resolve at runtime. In the Content Drawer, choose **New Blueprint** to create a
project-asset-root `.fpsobj`, or select an existing Game Object and choose **Open Blueprint**. Edit its
name and supported typed components in Details; resource references are project-relative. **Save Blueprint**
validates and reloads it through ResourceManager. Choose **Instantiate in Scene** to add a normal scene
entity that retains the resource reference. Its Inspector shows inherited weapon defaults and explicit
overrides separately; toggle an override field to set or clear it. Ctrl+S saves the Scene; Ctrl+Shift+B
saves the open Blueprint; Ctrl+Shift+W closes it, prompting if dirty. Ctrl+Z/Ctrl+Y undo and redo edits
in the active document.
Blueprint and Scene dirty markers are independent, and replacing/closing a dirty Blueprint prompts
Save / Discard / Cancel. Play continues to use a runtime scene copy. See
[`docs/architecture/game-object-composition.md`](docs/architecture/game-object-composition.md).

## Project context

- [Architecture and current boundaries](docs/architecture/runtime.md)
- [Initial decisions](docs/decisions/0001-foundation.md)
- [Dependency policy and licenses](LICENSES.md)
- [Contribution workflow](CONTRIBUTING.md)
- [Agent instructions](AGENTS.md)
- [Milestone status and next acceptance checks](docs/agent/status.md)
