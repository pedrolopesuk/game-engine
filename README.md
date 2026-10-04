# FPS Engine

A Windows-first, C++20, AI-assisted FPS engine built in small, tested vertical slices.
The authoritative roadmap is [the implementation contract](fps_engine_scope_and_ai_implementation_contract.md).

## Current capability: textured, depth-tested 3D scene (M1)

The executable renders a green checker floor and five textured, tinted objects with directional/ambient
lighting and depth testing. WASD moves a yaw-relative preview camera; captured mouse input looks around.
Resize recreates color/depth/pipeline resources; minimize pauses GPU work; restore resumes it.
The viewer is collision-free: player physics, gravity, jumping and combat are not implemented yet.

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
fetch the pinned spdlog, SDL3 and Vulkan-Headers sources. Builds now require `glslc` to compile
the project-authored scene shaders; CI installs the pinned SDK too. No model provider or credentials
are required. Runtime needs no compiler/SDK, but keep the generated `shaders` and `assets` directories beside
the executable. Normal launches need an interactive desktop,
a Vulkan driver loader and a Vulkan 1.1 GPU with graphics/presentation/swapchain support.
Default CTest uses SDL dummy video and explicit `--no-render` for process/platform tests.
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
.\build\windows-debug\fps_sandbox.exe --help
.\build\windows-debug\fps_sandbox.exe --log-file "build\session.log"
.\build\windows-debug\fps_sandbox.exe --frames 3
.\build\windows-debug\fps_sandbox.exe --require-validation --frames 120
.\build\windows-debug\fps_sandbox.exe --no-render
```

Default launches stay open. Use the window's **X** or **Alt+F4** to quit. `--frames N` is an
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

This opt-in check also posts W/Tab/Esc input to the test window, checks capture/focus reset, and
verifies live title-bar diagnostics. Run it from a foreground interactive terminal; Windows may
deny focus to background automation. It is separate from headless CTest. Human visual/controller
checks remain required as rendering/gameplay expands.

## Input and timing controls

Default action bindings are physical **W/A/S/D**, **Space** (jump), **Left Shift** (sprint),
**Left Mouse** (fire), and **R** (reload). WASD moves the preview camera at 4 m/s and Left Shift
makes it 8 m/s; diagonal movement is normalized. Jump/fire/reload remain input intent only,
not implemented combat/player actions. Press **Tab** to toggle relative mouse capture and **Esc**
to release it. Losing focus
or minimizing releases capture and clears held actions; focus regain never restores stale input.

Bindings can be changed without recompilation, for example:

```powershell
.\build\windows-debug\fps_sandbox.exe --bind move-forward=f --bind fire=mouse-right
```

Repeat `--bind` for different actions; duplicate overrides for the same action are rejected.
Actions: `move-forward`, `move-back`, `move-left`, `move-right`, `jump`, `sprint`, `fire`, `reload`.
Buttons: `a`..`z`, `space`, `left-shift`, `left-ctrl`, `mouse-left`, `mouse-right`, `mouse-middle`.
Multiple actions may intentionally share a key. Tab/Esc remain reserved shell controls.

The title reports real loop delta, rolling average milliseconds/FPS, movement intent, fire state,
relative mouse counts, capture, presented frames, six scene draws and camera X/Z position. FPS is the application loop rate,
not a GPU timestamp measurement. Vulkan presentation uses FIFO; only skipped/no-render loops idle.
The monotonic clock is independent of wall-clock changes. Diagnostics retain full stall deltas;
the separately exposed simulation-facing delta is clamped to 250 ms. There is no simulation
or fixed-step gameplay yet. Mouse counts are not multiplied by frame delta.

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

For a real scene/depth/screenshot/shutdown check, choose an existing writable directory and a **new**
output filename. The script opens its own test window, briefly uncovers it without keyboard focus,
captures the client area, checks texture contrast, the floor/background and orange-near-over-blue-far occlusion,
then closes it and checks clean synchronization logs:

```powershell
powershell -NoProfile -File tests/integration/renderer-visual-test.ps1 -Executable build/windows-debug/fps_sandbox.exe -ImagePath build/vulkan-scene.png
```

Manual check: launch normally; confirm checkers on the floor and colored objects; use WASD/Shift, Tab and
mouse look, then Esc; resize/minimize/restore, close and relaunch. A 1280×720 scene image was
captured and inspected on the reference RTX 5070. The near orange object hides the later-drawn
far blue object at image center, proving depth ordering rather than painter's draw order.

Shaders are compiled with `--target-env=vulkan1.1 -Werror` into `build/<preset>/shaders`.
Compiler diagnostics are build failures. Startup rejects missing/misaligned/oversized/invalid-magic
SPIR-V with a rebuild action. Do not copy only the EXE when testing outside its build directory.

## Original texture and material

`projects/fps-sandbox/assets/checker.json` is version-1, project-authored pattern data. The build's
`fps_assets` target converts it deterministically into `build/<preset>/assets/checker.bmp`, using
`scripts/build-checker.py`. Edit its two RGB colors/cell size, then rebuild to change the texture.
Unknown source versions fail instead of being interpreted or rewritten. Generated BMP/SPIR-V stays
in ignored build output; CI artifacts include both runtime folders.

`fps_resources` uses the existing SDL BMP decoder and returns owned, top-down RGBA8 pixels; SDL
types stay private. Startup loads an uncompressed 24/32-bit BMP inside the executable's `assets`
root, with a 16 MiB file limit and 2048×2048 decode limit. Missing, corrupt, unsupported or escaped
paths fail with rebuild/path guidance. The GPU uploads once to a device-local sRGB image, binds one
shared sampled-texture descriptor and applies per-draw tint/UV tiling. The floor repeats the pattern
eight times per face axis; objects use unit tiling. Resize preserves the texture/material.

This is the working M1 material/texture path, not a general asset cache or PBR/import editor. It uses
nearest sampling, one mip level and an opaque material. PNG/JPEG/glTF import, hot reload and generalized
resource IDs are later work. Next milestone: Jolt integration, fixed-step player collision/gravity/jump.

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

## Project context

- [Architecture and current boundaries](docs/architecture/runtime.md)
- [Initial decisions](docs/decisions/0001-foundation.md)
- [Dependency policy and licenses](LICENSES.md)
- [Contribution workflow](CONTRIBUTING.md)
- [Agent instructions](AGENTS.md)
- [Milestone status and next acceptance checks](docs/agent/status.md)
