# ADR 0002 — SDL3 persistent application shell

**Status:** implemented contract default. **Date:** 2026-10-03.
**Owner/approver:** project owner via the contract and persistent-launch feedback.

## Context and choice

The M0 executable completed its startup/shutdown test immediately. First-sprint Task 2 requires
a native window with event processing and clean user-controlled exit. Use pinned SDL3 3.2.28,
statically linked, behind the engine-owned `Window` API. Keep SDL native types private.
Split the application target from core so core logging/options tests remain window-independent.

Default launches stay open until close/quit. `--frames` is an explicit bounded automation/demo
mode with validated positive limits. Event handling and cleanup work with SDL dummy video for
CTest; native persistence/resize/minimize/close have a separate interactive-desktop smoke path.

## Alternatives and consequences

Adding a console pause would conceal the absent native application lifecycle. A Win32-specific
window implementation would replace the selected SDL boundary. Rendering the shell with SDL's
renderer would substitute the selected Vulkan architecture. None of those alternatives is used.

Static SDL adds source build and binary cost but avoids a missing SDL DLL on direct launch.
SDL GPU/render subsystems are disabled, and no graphics context is requested by the window yet.
The blank client area is expected. Idle pacing is not simulation timing. Input actions/capture
and monotonic/fixed timing remain the next task, followed by Vulkan bootstrap.
