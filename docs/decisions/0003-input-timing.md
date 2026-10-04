# ADR 0003 — Observable action input and monotonic frame timing

**Status:** implemented. **Date:** 2026-10-03.
**Owner/approver:** project owner via first-sprint Task 3 and continued implementation request.

## Context and decision

The persistent SDL window needs testable keyboard/mouse intent, safe capture/focus handling,
and frame-time diagnostics before introducing graphics/gameplay.

Core owns library-independent action/button/binding/state values. SDL event translation stays
inside platform. Initial bindings use validated CLI overrides instead of inventing a scene/project
configuration format or adding a JSON dependency before serialization has a consumer. Physical
letter keys, basic modifiers and three mouse buttons are supported; Tab/Esc are shell-reserved.

Frame boundaries clear action transitions and relative motion, preserving held intent. Focus loss
clears held/pressed/motion state and generates releases. Regaining focus does not automatically
restore keys or mouse capture. Mouse motion is raw relative counts, never delta-time-scaled.

FrameClock uses steady_clock. A fixed 120-sample ring preserves real loop deltas. FrameTiming
also exposes a 250 ms clamped delta for later simulation; current shell diagnostics distinguish
stall data and do not claim fixed simulation. Title diagnostics update every quarter-second.

## Alternatives and consequences

Using raw SDL events in gameplay would leak the platform boundary. Hard-coding keys directly
into controller/weapon code would prevent rebinding. A full configuration importer/editor is
premature. Render FPS must not be inferred from idle-loop FPS.

No dependency or serialization pin changes. When physics/gameplay arrives, add bounded fixed
accumulation and explicit command/edge consumption so multiple simulation ticks do not replay
one press. Current transitions are per event-loop frame, not an authoritative command stream.
