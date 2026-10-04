# Current implementation status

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
deltas; live title diagnostics show timing/input state. No fixed-step simulation exists yet.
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
camera; captured mouse changes yaw/pitch; no physics/player simulation exists yet.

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

## M1 local delivery complete; next slice: M2 physics and player

All M1 deliveries and local exit checks now have actual consumers and passing evidence. Hosted
CI and other hardware remain unverified; this does not claim full renderer/resource-system scope
or a distributable product. General mesh/image import, cache/reload, debug geometry/shadows and
scene serialization remain later capabilities.

Next smallest slice: review/pin Jolt, controlled fixed-step simulation, static arena collision and a
player character with gravity/jump/collision (first-sprint Task 6). Physics, weapons, scene/editor
workflows and multiplayer remain pending. No M3 editor work before the playable M2 loop is stable.
