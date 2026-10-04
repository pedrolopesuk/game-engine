# M0 local validation — 2026-10-03

## Environment

Windows x64 build 26200.9457; Visual Studio Build Tools 2026 18.7.1;
MSVC 19.51.36248.0; CMake 4.3.1-msvc1; Ninja 1.13.2; Python 3.14.6;
clang-format 20.1.8.

## Checks performed

- `scripts\build.cmd windows-debug --build-only`: fresh starter configure/build passed
  before core engine implementation.
- `scripts\build.cmd windows-debug`: core build and both CTest suites passed.
- `scripts\build.cmd windows-release`: fresh separate optimized configure/build and both
  CTest suites passed. First Release configure/build/test took 11.07 seconds including shell
  bootstrap and dependency population on this machine.
- After final C++ formatting/include changes, both Debug and Release build/test commands
  passed again with no emitted compiler warnings. Warm Debug configure/build/test took
  4.82 seconds (includes the shell bootstrap and incremental recompilation).
- `python scripts/check-format.py`: passed using the pinned formatter on a temporary
  PATH; tooling was installed into the preapproved temporary tools directory, not runtime.
- CTest executes `core.command-line` and `integration.application`. The latter runs five
  Python test cases covering process lifecycle, help/version, bad options, append/flush/release,
  and missing-parent/directory logging failures. The unit executable also repeats lifecycle
  initialization in one process, exercising the no-global-reset requirement.
- Direct `build\windows-debug\fps_sandbox.exe`: observed the ordered application startup,
  core initialized, core shutdown, application success events and exit code 0.
- Direct `build\windows-debug\fps_sandbox.exe --help`: observed documented usage and code 0.
- `scripts\build.cmd invalid-preset`: observed actionable preset message and code 2.

Final executable sizes: Debug 2,032,640 bytes; Release 222,720 bytes (PDB excluded).
These are whole-executable measurements, not isolated spdlog overhead or FPS benchmarks.

## Review and limits

Original `.md`/`.docx` scope documents were preserved. Git was initialized; no files were
committed and no remote was added. Source/build/dependency boundaries were reviewed; build
output is ignored, and no placeholder future modules, provider clients or credentials were added.

No GitHub hosted CI run or independent clean-clone run has occurred. Workflow configuration
is present; M0's hosted-CI exit criterion remains open until the owner publishes the repository
and a run passes. Fresh local build directories verify local dependency/toolchain setup only.
No GPU/window validation applies yet; no SDL/Vulkan capability is claimed. Another machine
and toolchain require separate checks. Project distribution licensing is not selected yet.

## Exact next task

Introduce a reviewed, pinned SDL3 dependency and a native application window with quit,
resize/focus handling and testable shutdown. Continue timing/input, then Vulkan, in first-sprint
order. Do not begin editor or multiplayer work from this M0 shell.
