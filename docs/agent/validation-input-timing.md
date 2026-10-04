# Input/timing validation — 2026-10-03

## Implemented

- Engine-owned move/jump/sprint/fire/reload actions, held/pressed/released state, physical
  letter/modifier/mouse bindings, and strict CLI `--bind action=button` overrides.
- Relative mouse counts only while captured, with Tab toggle/Esc release. Focus loss/minimize
  releases capture and clears input; focus regain does not restore stale holds or capture.
- Steady-clock real frame deltas, 120-sample rolling average/maximum, separate 250 ms-clamped
  deltas, and live timing/input diagnostics in the title. No rendering or simulation is claimed.
- Tab now has a press latch, suppressing duplicate non-repeat keydown events and repeats across
  frames until key release. This fixes the owner's observed enabled-then-disabled capture toggle.
- Build launcher checks every nonzero exit status, including negative tool statuses.

## Files and architecture impact

`engine/core/input.*` and `timing.*` implement pure, testable engine types. `command-line.*`
validates binding overrides. `engine/platform/window.*` translates native input and owns capture;
platform links core, while core remains SDL-independent. `application.cpp` consumes live input
and timing; `main.cpp` documents the new controls. `CMakeLists.txt` registers the additional
core test executable; `scripts/build.cmd` handles nonzero statuses correctly. Unit/process/platform
tests and the native desktop script cover the new behavior. README, architecture, status and
ADR 0003 describe the current interfaces and limitations.

No dependency versions, provider integrations or serialized formats changed. Bindings are startup
CLI data rather than a new persistent scene/project format.

## Builds and automated tests

- `scripts\build.cmd windows-debug`: final implementation build passed; 4/4 CTest suites passed.
- `scripts\build.cmd windows-release`: final implementation build passed; 4/4 CTest suites passed.
- `python scripts/check-format.py`: clang-format 20.1.8 check of project-owned C++ sources.

CTest suites: `core.command-line`, `core.input-timing`, `integration.application`,
`integration.platform`. Coverage includes binding validation/duplicates, taps/held/release/repeat,
opposing movement, unfocused input, focus reset, invalid/nonfinite deltas and motion, rolling
stall eviction, monotonic sampling, native-event keyboard/button/motion translation, capture
release/reset, and duplicate Tab press regression. Existing logging/lifecycle/failure tests pass.

The initial Debug link was blocked by the owner's running executable (LNK1168). The old batch
script's `if errorlevel 1` missed a negative CMake/linker status and continued to stale process
tests. Checks now compare against zero explicitly. After the owner closed the old window, the
new Debug executable linked successfully. The initial stale-process run is not counted as a
successful new build. A later attempted locked-file check found the window already closed;
it did not reproduce the negative failure after the script fix, so that scenario remains reviewed
from the code rather than claimed as a passing failure-path rerun.

## Desktop and manual verification

`python tests/integration/native-window-test.py build/windows-debug/fps_sandbox.exe` observed
a persistent visible window and live title diagnostics, but the harness could not acquire
foreground keyboard focus. The full keyboard/capture desktop automation did **not** pass here.
The test now waits for visibility during creation, checks foreground focus explicitly, and reports
diagnostics/cleans up on failure. Its virtual-key messages use SDL's accessibility-keyboard path;
it does not claim hardware-keyboard coverage.

The owner manually confirmed W changes movement intent. The owner then reported a single Tab
press logging capture-enabled followed by capture-disabled. After adding the Tab press latch and
regression tests, the owner explicitly confirmed: one Tab press leaves capture on, Esc releases it.
Focus loss/minimize reset is covered by injected native-event tests; human focus-reset confirmation
is not claimed.

For manual verification: launch the Debug executable and click its black client area; hold W,
observe `move=0,1`; press/release Tab once and confirm `capture=on`; press Esc and confirm off.
Hold W/capture, Alt+Tab away and back, confirm movement zero and capture off. Rebinding example:
`fps_sandbox.exe --bind move-forward=f --bind fire=mouse-right`. Close the window before rebuilding.

## Limits and next task

The screen remains blank. No player, combat, Vulkan, fixed-step simulation, controller/gamepad
integration or persistent binding editor exists yet. Input transitions are loop-frame intent, not
server-authoritative commands. Title FPS is idle-loop FPS, not GPU FPS; stats keep stalls visible.
The ring uses fixed storage; title formatting occurs once per quarter-second. No performance target
or frame-budget compliance is claimed. Hosted CI remains unrun; no commit/remote was created and
owner-authored scope documents were preserved.

Next: first-sprint Task 4, Vulkan initialization/clear frames, validation, swapchain resize/minimize
handling and ordered shutdown, with explicit GPU/visual acceptance checks.
