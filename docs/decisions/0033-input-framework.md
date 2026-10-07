# ADR 0020 — Production input framework (first vertical slice)

- **Status:** Proposed - needs human review
- **Date:** 2026-10-07
- **Owner/approver:** project owner (R3 Gameplay Framework & Visual Scripting)
- **Issue:** GitHub #16 "Production input framework"

## Context

The engine ships a working but minimal input path: `core::InputState` maps a fixed
`InputAction` enum to a fixed `InputButton` enum via a hardcoded `defaultInputBindings()`,
translated from SDL keyboard/mouse events inside `engine/platform/window.cpp`. There is no
gamepad, no context stack, no persistent rebinding (only ephemeral CLI `--bind`), no dead-zone
or trigger handling, and no input debug visibility. Issue #16 asks for an Enhanced-Input-style
data-driven framework.

## Decision

Introduce a new `engine/input/` module (`fps_input`) that is **additive** — it does not remove or
rewrite the existing `core::InputState`/`Window` path. The InputManager:

1. **Data-defined action maps and contexts.** Actions and bindings are loaded from a versioned
   text asset (`input-actions.fpsinput`, format `fps-input-map 1`) that defines named contexts
   with integer priority and named actions with one-or-more bindings. The default file
   reproduces the exact current keyboard/mouse defaults (WASD, Space jump, LeftShift sprint,
   LMB fire, R reload, F reset, P pause, Q return) so migration is behavior-identical.

2. **Context stack / priority.** `InputManager` maintains a stack of named contexts sorted by
   priority. The active highest-priority context "owns" input for its actions; lower-priority
   contexts are suppressed for bindings the higher context consumes. Both keyboard/mouse and
   gamepad events flow through the same evaluation.

3. **SDL3 gamepad.** `SDL_INIT_GAMEPAD` is added alongside `SDL_INIT_VIDEO` in `Window`. SDL
   gamepad device/axis/button events are translated into engine-owned `InputEvent` variants
   (no SDL types leak past the platform boundary). Gamepad buttons map to a stable
   `GamepadButton` enum; axes are normalized to −1..1 (sticks) and 0..1 (triggers).

4. **Hot-plug.** `SDL_EVENT_GAMEPAD_ADDED`/`SDL_EVENT_GAMEPAD_REMOVED` are translated into
   `GamepadDeviceEvent`s; the manager tracks connected gamepads by SDL instance id and logs
   connect/disconnect.

5. **Dead zones / triggers / modifiers.** Each `Binding` carries a `deadZone` (analog stick
   dead-zone), a `threshold` (trigger activation threshold), `invert` (axis flip), and a
   `modifiers` bitmask. Modifiers cover Ctrl/Shift/Alt (left/right distinguished) and gamepad
   shoulder buttons, enabling chord bindings.

6. **Rebinding with persistence.** Runtime `InputManager::rebind()` replaces an action's
   bindings in a given context. `saveUserBindings(path)` / `loadUserBindings(path)` persist
   overrides to a user-settings file **outside project assets** (platform user-data dir, e.g.
   `%LOCALAPPDATA%\fps-engine` on Windows). The user file only lists rebound actions; defaults
   fill the rest.

7. **Debug overlay / log.** `InputManager::debugDump()` returns a string of active contexts
   (name + priority) and their current action states. The sandbox logs this every 0.25 s.

8. **Bridge to `core::InputState`.** `InputBridge::toInputState(...)` converts the active
   gameplay context's resolved action states into a `core::InputState` (one new
   `setAction()` method). The Player/Camera continue to consume `InputState` unchanged — no
   gameplay signatures change.

9. **SDL-independent event injection.** `InputEvent`s are engine-owned, so the InputManager
   is fully testable with simulated keyboard/mouse/gamepad events — no SDL or hardware
   required for unit tests.

## Alternatives considered

- **Replace `core::InputState` entirely.** Rejected: requires rewriting Player, Camera,
  platform tests, and CLI `--bind` tests. The additive bridge is smaller and reversible.
- **Reuse SDL_GameController mapping strings.** Rejected: couples engine data to SDL's
  textual format and bypasses the data-defined action map the issue requests.
- **Add a JSON dependency.** Rejected: the project deliberately uses small custom text parsers
  for every format; adding a JSON library for one subsystem violates the dependency policy.
- **Full Enhanced Input parity (chords, triggers, IA curves, per-actor layers).** Out of
  scope for this first slice; chord/modifier and trigger-threshold basics are delivered.

## Consequences

- New `engine/input/` C++ module + `fps_input` static library; linked by `fps_platform`,
  `fps_application`, and tests.
- `Window` gains `SDL_INIT_GAMEPAD` and gamepad-event translation plus an optional
  `InputEventSink` callback; existing `input()`/`InputState` API is unchanged.
- New project asset `assets/input-actions.fpsinput`; default keyboard/mouse bindings are
  byte-for-byte equivalent to the current hardcoded defaults.
- `core::InputState` gains one additive `setAction()` method; no existing method or test
  changes.
- User rebinding file lives outside the project tree (per-issue requirement).
- No new third-party dependency; SDL gamepad API is part of the already-pinned SDL3.

## Remaining scope (later slices)

Full R3 Enhanced Input parity: chord recognition, trigger curves, per-device
sensitivity curves, input tracing/recording, editor Input Mapping editor widget, and
multi-player local input assignment. These are intentionally deferred.
