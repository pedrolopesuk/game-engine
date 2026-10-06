# Task 6 physics/player validation — 2026-10-04

## Implemented behavior and files

- `cmake/Dependencies.cmake`, LICENSES and CMake: reviewed MIT Jolt 5.3.0 full commit pin, static
  library-only source integration; private library headers; explicit safe parent runtime/exception
  boundary, SSE2 options, no runtime network/provider dependency. Both fetched HEADs match the pin.
- `engine/scene/arena.hpp`, renderer/tests: one original source of floor/five objects/four walls
  transforms; actual ten draws and matching static collision boxes. Existing texture/depth path retained.
- `engine/physics/world.*`: actual Jolt system/virtual capsule, filters, local job/temp allocator,
  explicit registration lease, controlled stepping, contacts, gravity/jump, reset and teardown.
- `engine/core/timing.*`, input, `gameplay/fps/player.*`: fixed accumulator, normalized yaw movement,
  buffered/cancelled press commands, immediate velocity policy, interpolated camera and strict tuning.
- Sandbox application/main/platform path service: project-owned composition, runtime Player consumer,
  debug feet/grounded/vertical velocity/ticks, F reset help. Core library has no gameplay dependency.
- Player/config failure/native tests and format script: real acceptance paths; gameplay now formatted.

Version-1 player.cfg is engine-owned runtime data, copied from original source assets; unknown versions
are rejected, never migrated/rewritten silently. All seven fields are required. Canonical asset-root
containment and bounded 4096-byte reads are checked. Config ranges are documented in README. There is
no raw-memory/pointer serialization, editor, weapon stub or placeholder collision implementation.

## Commands and test results

```powershell
scripts\build.cmd windows-debug --gpu-tests
scripts\build.cmd windows-release --gpu-tests
python scripts/check-format.py
```

Debug and Release pass **9/9 CTest suites**, including `integration.player` without window/GPU/network
and strict GPU/lifecycle/asset/config failures. Formatting passed with clang-format 20.1.8, including
gameplay. No new compiler warning was waived. Initial compilation exposed formatter ordering of Jolt's
required first header, deprecated C++20 u8path use and a missing platform declaration include; all were
fixed, not suppressed. Source/library/header review retained the parent warning/exception policy.

Physics tests use actual Jolt contacts and assert:

- Drop from Y=3, land with feet within .04 m of the floor and grounded; two independent overlapping
  worlds retain registration, and sequential worlds recreate safely after last-owner cleanup.
- Run into orange object at 8 m/s: stop at Z=.02..15 rather than pass through; perimeter wall stops
  X=7.4..7.6; grounding persists. Invalid non-planar velocity is rejected.
- Exactly 60 ticks in one second at render 30/60/120/144 Hz, with physical position equal within
  1e-5 m. Walk covers four meters; half-second sprint covers four; diagonal speed is normalized.
- Mouse counts/sensitivity update look even at zero dt, inversion reverses pitch, W follows yaw.
  Jump survives a zero-tick press frame; peak is 1..1.35 m, airborne presses do not boost it, held
  Space lands without bouncing. Focus loss cancels pending jump/movement; F restores spawn on a tick.
- A .25 s stall runs eight ticks and drops seven; dropped backlog does not reappear. Invalid deltas,
  cfg missing/unknown/duplicate/future/oversized values and non-finite tuning fail and recover.

The GPU/config process suite copies only test-owned temporary EXEs/assets/shaders. Future version and
NaN jump tuning fail with exit 1 and correction guidance, unwind the already-created renderer with
zero validation errors/warnings, then recover with valid data and ordered physics shutdown. Existing
missing shader/loader/layer/BMP and headless tests remain passing. Plain CI runs include actual headless
physics but omit GPU tests explicitly; hosted CI has not been executed.

## Actual visual evidence and native blocker

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/integration/renderer-visual-test.ps1 -Executable build/windows-debug/fps_sandbox.exe -ImagePath C:/Users/main/AppData/Local/Temp/opencode/vulkan-player-20261004.png
python tests/integration/native-window-test.py build/windows-debug/fps_sandbox.exe
```

The **1280×720 screenshot passed and was inspected**: enclosed checker arena viewed from the physical
player eye, floor/objects/perimeter walls, correct near-orange depth occlusion, center RGB 196,123,63
and texture red range 122..196. Core/synchronization validation and teardown were clean. This checks
actual runtime camera/scene wiring, not a visual claim from CPU tests alone.

**Native test did not pass.** Windows denied foreground focus before the W/Space/F checks. The script
closed its owned process cleanly, with zero Vulkan errors/warnings. A temporary attach-input-queue
focus experiment also failed and was removed. The original foreground requirement remains; no global
OS setting, privileged focus bypass, fake native input or acceptance weakening is shipped. Scripted
Jolt commands pass headlessly, but native keyboard and subjective feel require manual confirmation.

Manual acceptance (about one minute):

1. Run `.\build\windows-debug\fps_sandbox.exe`, click the window, Tab for captured mouse look.
2. WASD/Shift walk/sprint into the orange object and outer walls; collision must stop passage.
3. Space jumps and lands; press again while airborne and hold through landing: no extra jump/bounce.
4. F restores spawn/view, Esc releases capture; focus away, resize/minimize/restore, then close/relaunch.

Optional repeat native automation from a foreground interactive terminal with the command above.
Owner confirmation is required before marking Task 6 fully accepted or starting Task 7 combat.

## Costs and limitations

Measured final EXE sizes: Debug **11,165,184 bytes**, Release **3,109,376 bytes**, excluding PDB.
Whole Jolt static libraries are 45,912,206 / 18,698,858 bytes. First admission adds roughly 140 library
compilation actions plus PCH; subsequent builds reuse them. Each World reserves 4 MiB temporary memory,
64 body capacity, 128 pair/contact capacity and 1024 job slots. Only ten static bodies/one capsule are
used. Actual process/driver memory and simulation p95/p99 are not measured; test duration is not a
physics/frame-time performance claim. Rendering submits ten rather than six primitive draws.

Single-player standing controller, static boxes, no dynamics/platforms/stair stepping/crouch/capsule
debug visualization/raycast interface/combat. Capsule virtual state is owned separately from Jolt rigid
bodies and would need explicit future save/authority handling. World coordinates match RH +Y meters;
same-toolchain render-rate equivalence does not claim network/cross-platform determinism. Application
still blocks during synchronous startup/resize as previously documented. Higher jumps/lower gravity
can clear arena walls; falling below -20 m resets. New UTF-8 path service is implemented, but this
verification used the existing ASCII checkout path and reference Windows/MSVC/RTX 5070 machine.

Next: complete the native/manual check, then Task 7 hitscan raycasts, cadence/ammo/reload/health and
crosshair. Full M2 exit criteria are not claimed here. No Git commit/remote was created; original scope
documents remain preserved.
