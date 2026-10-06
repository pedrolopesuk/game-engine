# M2 first-sprint sign-off (Tasks 6–8) — 2026-10-04

## Demonstrated loop

One command builds, tests and runs the reference sandbox:

```powershell
.\scripts\build.cmd windows-debug --gpu-tests
.\build\windows-debug\fps_sandbox.exe
```

Controls: WASD walk, Shift sprint, Space jump, F reset, Tab/Esc capture, LMB fire, R reload. The
player collides with the graybox and perimeter, jumps only from ground, fires Jolt raycasts at three
100-health targets, takes/reloads ammunition, and sees ammo/health numbers, a crosshair and hit/
reload feedback. The owner manually confirmed movement/jump/reset and combat/reload behavior.

## Contract M2 exit criteria

| Criterion | Evidence |
|---|---|
| Move, aim, fire, hit, damage, reload, restart | Actual Jolt + combat tests in `integration.player`; owner manual confirmation; screenshot |
| Timing independent of render FPS | Physical state equal at 30/60/120/144 Hz; combat/ammo/cadence run on the 60 Hz fixed step |
| Automated core state transitions | Player/weapon/health/reload/jump/focus/reset and invalid-data tests pass in Debug and Release |
| Visible scene + resize/minimize/restore + clean shutdown | Strict GPU lifecycle tests; inspected 1280×720 captures with core/synchronization validation clean |
| Renderer/config errors visible | Missing/loader/layer/shader/BMP/player/weapon failure tests fail with actionable messages and recover |

## First-sprint Task 8 acceptance

- Unit/CPU tests cover weapon cadence/ammo/reload and target health/death; integration tests are
  repeatable via CTest and the `scripts\build.cmd` entry point.
- Controls and limitations are documented in README/`--help`, `docs/architecture/runtime.md`, ADRs
  0007/0008 and the per-slice validation reports.

## Open items / limitations

- Native scripted input is blocked by Windows foreground focus; the owner confirmed manually instead.
- HUD is numeric (bitmap digits) plus crosshair/hit/reload feedback; no labels, bars or target health
  labels are drawn. `targetHealth` is the summed remaining health of all targets.
- Weapon has no spread/recoil/falloff/penetration or switching; targets are static. Physics has no
  dynamics, stairs, crouch or debug-shape drawing. Only the reference Windows/MSVC/RTX 5070 machine
  is verified; hosted CI has not run.

M2 is stable enough to serve as the reference project. M3 editor work may begin after this sign-off.
