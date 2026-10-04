# Vulkan bootstrap validation — 2026-10-04

## Implemented

Default launches use a native Vulkan window, driver-loaded Vulkan 1.1 instance/device/surface,
compatible GPU selection, swapchain, image views/framebuffers, color clear render pass and
two synchronized command-buffer slots. A uniform blue frame is submitted and presented.
Resize/out-of-date/suboptimal handling recreates the swapchain; minimize/zero extent pauses
acquisition until restoration. Explicit finish verifies completion before ordered RAII shutdown.

Khronos validation and synchronization checks are enabled where available and route warnings/errors
through the engine logging facade. Strict validation never silently becomes disabled. The title
tracks actual successful presentation count. No per-frame GPU resources are allocated.

## Changed files and boundaries

- `engine/renderer/renderer.*`: engine-facing API and private Vulkan backend/resource ownership.
- `engine/platform/window.*`, `window-native.hpp`: Vulkan-capable window flag and implementation-only
  native bridge. SDL/Vulkan handles do not enter gameplay/public renderer APIs.
- `engine/core/application.cpp`, `command-line.*`, `log.*`, sandbox `main.cpp`: runtime rendering,
  explicit no-render/strict validation modes, warning/error facade, updated diagnostics/help.
- `CMakeLists.txt`, `cmake/Dependencies.cmake`, `BuildOptions.cmake`, `scripts/build.cmd`: pinned
  Vulkan-Headers and renderer/test targets; GPU acceptance flag is opt-in and strict.
- Unit/process/platform tests, `renderer-tests.cpp`, `renderer-failure-test.py`,
  `renderer-visual-test.ps1`, native-window smoke script: applicable regression and GPU checks.
- README, dependency/license review, runtime architecture, milestone status and ADR 0004:
  current behavior, test commands, ownership and remaining scope.

Protected interfaces/build/dependencies were reviewed for native-type leakage, hidden runtime
SDK/provider requirements, partial initialization cleanup and accidental GPU requirements in CI.
Source pin: Vulkan-Headers `29f979ee5aa58b7b005f805ea8df7a855c39ff37` (1.3.296). No other engine
dependency pins changed. Owner-approved SDK installation is development tooling only.

## Environment and SDK installation

Windows x64 26200.9457; MSVC 19.51.36248.0; CMake 4.3.1-msvc1; Ninja 1.13.2; Python 3.14.6;
NVIDIA GeForce RTX 5070, Windows graphics-driver version 32.0.16.1664.

The owner approved official Vulkan SDK 1.3.296.0 after confirmation of the 175,501,856-byte
(176 MB / 167 MiB) installer. Winget verified its SHA-256 and installed successfully:

```powershell
winget install --id KhronosGroup.VulkanSDK --exact --version 1.3.296.0 --source winget --accept-package-agreements --disable-interactivity --silent
```

Package source/publisher/license metadata and LunarG's aggregate license summary were reviewed
before execution. Normal engine builds/run still use pinned headers and the installed driver loader,
not an SDK import library or required SDK path. No SDK binaries are bundled in the engine.

## Builds and automated acceptance

```powershell
scripts\build.cmd windows-debug --gpu-tests
scripts\build.cmd windows-release --gpu-tests
python scripts/check-format.py
```

Both build commands passed with **6/6 CTest suites passing** and no emitted compiler warnings.
Formatting uses clang-format 20.1.8. The default non-GPU configure/build was also checked earlier;
the existing four headless/core suites pass with explicit no-render process launches.

GPU scenario: 120 initial frames, native resize, eight frames, minimize/skip, restore/eight frames,
then full renderer destruction/recreation and repeat. Each renderer cycle presented 136 frames
and reported **zero validation errors and warnings**, with core and synchronization validation
confirmed enabled. Final GPU test times were 2.55 s Debug / 2.74 s Release; entire CTest runs
were 4.87 s / 4.94 s including failure/recovery tests. These are acceptance durations, not FPS
or throughput benchmark claims.

Failure/recovery tests cover:

- Dummy SDL cannot create a Vulkan window; default startup fails instead of falling back.
- Explicit empty child-process `VK_LAYER_PATH`: strict validation fails with an install action,
  while normal rendering reports unavailable validation and still presents real Vulkan frames.
- Missing child-process `SDL_VULKAN_LIBRARY`: startup fails without success/fallback; the next
  normal strict launch recovers. Environment overrides do not modify the owner's global settings.
- `--require-validation` with `--no-render` and duplicate flags fail argument validation.
- Unknown wrapper options exit 2 before tools are run.

Headless tests retain configuration/input/logging/window lifecycle coverage. Hosted GitHub CI
has not run; optional GPU gates are not presented as passed by hosted/headless configuration.

## Visual inspection and shutdown

Executed the real desktop capture/color test:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/integration/renderer-visual-test.ps1 -Executable build/windows-debug/fps_sandbox.exe -ImagePath C:/Users/main/AppData/Local/Temp/opencode/vulkan-clear.png
```

Captured a **1280×720** client image; diagonal/center samples were uniformly **RGB 44,85,118**.
The actual screenshot was inspected and showed a solid blue frame, not black/stale content.
The script-owned window closed through WM_CLOSE; 689 frames were presented, GPU shutdown preceded
platform/core shutdown, and the captured log reported **zero core/synchronization errors/warnings**.
Artifacts are in the approved temporary directory, not staged/build-source files.

Manual owner steps: run `build\windows-debug\fps_sandbox.exe`; confirm stable blue, drag the border,
minimize/restore, close and relaunch. Input controls remain Tab capture/Esc release and configurable
action keys. Extended human responsiveness/controller testing and other hardware remain separate
checks; the screenshot/automated native operations are not mislabeled as human testing.

## Cost and known limitations

Executable sizes: Debug 6,919,680 bytes; Release 1,987,072 bytes (PDB excluded). GPU objects are
fixed frame/swapchain resources; recreation uses device-idle and may briefly block during resizing.
Loop FPS is not GPU timestamp timing. Only the RTX 5070 unified-queue case is hardware-certified
in this slice; separate queue-family and other platform paths are not claimed verified.

The clear pass needs no graphics draw pipeline/shaders; those are intentionally added with
mesh/camera/depth rendering in Task 5. There is no 3D scene, texture import, physics/player,
weapons/editor or multiplayer yet. Device-loss errors terminate cleanly rather than rebuilding
the entire graphics device automatically. This slice advances M1 but does not complete its scene
exit criteria. Scope documents were preserved; no commit or remote was created.

## Next task

First-sprint Task 5: engine math/camera conventions, shader/draw pipeline, primitive mesh buffers,
transforms and depth-tested floor/multiple objects with visual camera/depth acceptance.
