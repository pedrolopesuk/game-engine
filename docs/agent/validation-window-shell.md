# SDL3 application-shell validation — 2026-10-03

## Implemented and architecture impact

Default application launches now create a resizable native 1280×720 window and stay open
until close/quit. Events are logged for resizing, focus, minimize and restore. Successful exit
destroys the window and releases SDL video before core shutdown/flush. Member RAII also
releases initialized video if window creation fails.

`fps_platform` owns the SDL3 implementation behind `Window`/`WindowEvent`; `fps_application`
combines it with core. `fps_core` itself remains platform-independent. SDL 3.2.28 is pinned
at `7f3ae3d57459e59943a4ecfefc8f6277ec6bf540`, statically linked; SDL GPU/render subsystems
are disabled. `--frames N` adds explicit bounded automation, with strict 1..1000000 validation.
No serialization format, Vulkan renderer, input binding or gameplay subsystem is added.

## Files changed and purpose

- `CMakeLists.txt`, `cmake/Dependencies.cmake`, `LICENSES.md`: target split, SDL source pin,
  dependency/license review and test registration.
- `engine/platform/window.*`: native window ownership and engine-facing event translation.
- `engine/core/application.*`, `command-line.*`, `projects/fps-sandbox/main.cpp`: persistent
  lifecycle, validated bounded launches and updated help text.
- `tests/unit/core-tests.cpp`, `tests/integration/application-test.py`, `platform-tests.cpp`,
  `native-window-test.py`: bounded parsing, process failure paths, event/lifecycle checks and
  opt-in native desktop smoke check.
- `README.md`, `docs/architecture/runtime.md`, `docs/agent/status.md`,
  `docs/decisions/0002-sdl-window.md`, this report: current behavior and next slice.

## Build and tests

- `scripts\build.cmd windows-debug`: passed; 3/3 CTest suites passed.
- `scripts\build.cmd windows-release`: passed; 3/3 CTest suites passed.
- `python scripts/check-format.py`: pinned clang-format 20.1.8 check.
- `python tests/integration/native-window-test.py build/windows-debug/fps_sandbox.exe`:
  passed with the native Windows video driver. The check observed a visible window still
  running after two seconds, changed its client size, minimized/restored it, sent WM_CLOSE,
  observed exit code 0 and verified successful flushed shutdown logs.

Process integration tests use dummy video and test bad-driver initialization failure followed
by successful recovery. C++ platform checks validate resize/focus/minimize/restore/close/quit
translation, unrelated-window event filtering, positive dimensions, and repeated window/application
initialization/destruction with no remaining video references. Core logging tests remain window-free.

An initial test build found a signed/unsigned comparison in the new frame-limit assertion;
it was corrected. The injected-event test initially assumed SDL polling had no cycle boundary.
Review of upstream SDL's sentinel implementation showed pushed events can land in the next
poll cycle; the test now performs bounded cycle polling like the real loop and keeps all event
assertions. No test was removed or disabled.

Initial Release configure/build/test with SDL took 29.14 seconds on the documented reference
environment (includes source population; Debug work was concurrent). Final executable sizes:
Debug 6,712,832 bytes; Release 1,937,408 bytes, PDB excluded. These are whole-program costs,
not a rendering/simulation performance benchmark. Final builds emit no compiler warnings.
SDL's optional PkgConfig/LibUSB discovery messages are expected on this Windows configuration;
those optional packages are not required by the shell.

## Manual verification and limitations

Native desktop operations were automated; human visual inspection was not performed. To check
by hand, run `build\windows-debug\fps_sandbox.exe`, leave it open, drag its border, minimize and
restore it, then close with X or Alt+F4. Relaunch and confirm it opens again. The client area is
blank because no renderer exists yet. Do not interpret a blank window as a failed rendered scene.

Hosted GitHub CI and other machines remain unverified. No commit or remote was created and the
owner's scope files were preserved. The idle delay is not fixed-step simulation or a frame-rate
guarantee. Configurable action input, capture, monotonic timing, Vulkan and gameplay remain pending.

## Next task

First-sprint Task 3: testable action input and monotonic/fixed timing, with focus-loss reset and
safe mouse capture; then Vulkan bootstrap in the required sequence.
