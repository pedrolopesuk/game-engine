# Mesh/camera validation — 2026-10-04

## Implemented

An original indexed cube (24 face-normal vertices, 36 uint16 indices) is uploaded once and reused
for a green floor plus five colored objects. Vertex/fragment GLSL, an actual graphics pipeline,
80-byte MVP/tint push constants and directional/ambient lighting render the scene. Each swapchain
image owns its depth image/memory/view; depth is cleared to 1 and compared with LESS.

Core Camera/Vec3/Mat4 values define RH meters, +Y up, -Z forward, radians and column-major/column
vectors. Projection uses Vulkan depth 0..1 and flips Y; invalid/unrepresentable data is rejected.
WASD moves the horizontal preview camera at 4 m/s, Left Shift selects 8 m/s, diagonal intent is
normalized, and captured relative mouse counts change yaw/pitch without delta scaling. Pitch is
clamped. Focus loss stops movement/capture. This is presentation-only movement, not player physics.

## Files changed and architecture impact

- `engine/core/camera.*`, `tests/unit/camera-tests.cpp`: engine math/camera values, projection,
  preview input integration and CPU acceptance tests.
- `engine/renderer/renderer.*`, `engine/renderer/shaders/scene.vert`, `scene.frag`: mesh/index upload,
  shader loading, draw pipeline, per-image depth, six transformed draws and camera API.
- `engine/core/application.cpp`, sandbox `main.cpp`: actual camera consumer, scene startup/control
  descriptions and live camera/draw diagnostics.
- CMake/CI workflow: required build-time glslc custom commands, camera test, pinned SDK install in
  CI, shader artifact collection. LICENSES records the tool boundary and provenance.
- Renderer/failure/native/visual tests: camera change, draw-count and depth checks, missing/invalid
  shader errors, actual native W camera displacement and scene pixel acceptance.
- README, architecture, milestone status and ADR 0005: build/runtime changes and exact next slice.

Public renderer data remains engine-owned; Vulkan/SDL types stay private. Dependency source commits
and serialization formats are unchanged. `glslc` is now a build requirement, unlike the earlier
clear-only bootstrap: SDK 1.3.296.0 is the reviewed developer/CI baseline. Its printed compiler
versions were shaderc v2023.8/v2024.3, SPIR-V Tools v2024.4 and packaged glslang 11.1.0 metadata.
GLSL/SPIR-V is project-authored source/generated build output, not copied third-party shader code.
Runtime needs generated `shaders/scene.vert.spv` and `scene.frag.spv` beside the EXE, not the SDK.

## Builds/tests

```powershell
scripts\build.cmd windows-debug --gpu-tests
scripts\build.cmd windows-release --gpu-tests
python scripts/check-format.py
```

Both final builds passed with **7/7 CTest suites passing** and no compiler warnings. Formatting
passed with clang-format 20.1.8. Final CTest durations were 8.88 s Debug / 8.71 s Release; these
are correctness-test durations, not performance claims.

CPU tests verify near/far mapping to 0/1, Y flip, column-major transforms, 60/120 Hz equivalent
camera distance, normalized diagonals, pitch clamp and non-delta-scaled look, focus stop, invalid
aspect/clip/NaN/model scale and finite-input projection overflow rejection.

GPU tests retain strict Khronos core/synchronization validation, resize/minimize/restore and two
full renderer lifecycles; they assert six actual indexed draws and change camera position/yaw.
Shader missing/invalid-size tests copy only a script-owned temporary EXE and report actionable
failure/rebuild guidance without modifying source shaders. Existing loader/validation recovery,
headless lifecycle, input and logging suites remain passing. No failing test was removed/weakened.

The first GPU run found SYNC-HAZARD-WRITE-AFTER-WRITE on a reused depth attachment's layout
transition after resize. The external dependency now includes prior early/late depth stages and
depth-write access before the next color/early-depth use. Strict Debug/Release runs after the fix
reported **zero errors and warnings**. GPU objects are not allocated per frame.

## Actual visual/native verification

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/integration/renderer-visual-test.ps1 -Executable build/windows-debug/fps_sandbox.exe -ImagePath C:/Users/main/AppData/Local/Temp/opencode/vulkan-scene.png
python tests/integration/native-window-test.py build/windows-debug/fps_sandbox.exe
```

The captured 1280×720 image was inspected: green floor, cyan/magenta/yellow objects and an orange
near object, with the farther blue object partially occluded. The near orange object is drawn
before the farther blue object. Center RGB **196,123,63** remains orange; floor/background checks
also passed, proving depth ordering rather than simply drawing near objects last. The screenshot
scenario presented 131 frames and exited with zero core/synchronization errors/warnings.

The native input check passed live diagnostics, actual W camera displacement (Z below 5.8 from
starting 6), Tab/Esc capture, focus reset, resize/minimize/restore and user-style close. Operations
were automated; subjective controller feel remains an owner check. Artifacts live in the approved
temporary directory, not in repository source or staged files.

Manual steps: run the sandbox, click it, WASD around the objects, Left Shift to move faster, Tab
to capture and look with the mouse, Esc to release. Resize, minimize/restore, then close/relaunch.
Objects can be passed through because collision/physics is not implemented yet.

## Cost/limitations/next task

Measured final whole-EXE sizes: Debug 7,014,400 bytes; Release 2,018,816 bytes, PDB excluded.
Shader files total 2,316 bytes (vertex 1,748; fragment 568).
Depth allocation is per swapchain image and extent; a 1280×720 D32 image has roughly 3.52 MiB
of raw pixels before driver allocation overhead. No actual VRAM budget or production FPS target
is claimed. Resize waits for GPU idle. Only the reference RTX 5070/Windows toolchain is certified.

Transforms are translation/positive axis scaling; lighting is basic color shading, not PBR.
Texture import/material binding, general scene entities/serialization, physics/gravity/jump/combat,
editor and multiplayer remain pending. No empty subsystem is counted as delivered. Hosted CI
configuration changed to install the pinned shader compiler and collect runtime shader artifacts,
but a hosted run is not claimed. No Git commit/remote was created and scope documents were preserved.

Next smallest milestone-ordered slice: original texture upload/material consumption to complete
remaining M1 delivery, then Jolt/player physics in M2/first-sprint Task 6.
