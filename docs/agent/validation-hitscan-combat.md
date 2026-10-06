# Task 7 hitscan combat validation — 2026-10-04

## Delivered behavior and files

A held **LMB** fires an actual Jolt raycast from the interpolated eye along yaw/pitch. The nearest hit
wins, so a wall or object blocks a target behind it. Each of three 100-health targets takes damage
once per valid hit and stays destroyed at zero. Cadence, ammo and reload advance on the movement
fixed step; **R** reloads and firing empty auto-reloads from reserve. A real GPU crosshair is drawn,
hits flash a red hit-marker and tint the hit target, and the title reports magazine/reserve, per-target
health and kills. Logs record reload-start, hit and target-down events.

- `engine/physics/world.*`: `RayHit` + `raycast`, target object layer, shared target bodies with user data.
- `engine/scene/arena.hpp`: three elevated original target boards (`target` id shared with physics).
- `gameplay/fps/combat.*`: `WeaponConfig`/loader, `WeaponState`, `TargetState`, `CombatEvents`, tick logic.
- `gameplay/fps/player.*`: Combat ownership, reload command buffering, per-tick aim/origin, frame fields.
- `engine/renderer/renderer.*`, `shaders/overlay.vert`, `shaders/overlay.frag`: overlay pipeline,
  `setTargetTints`, `setHud`; scene draw count now 13 with targets.
- `projects/fps-sandbox/application.cpp`, `main.cpp`, `assets/weapon.cfg`, CMake/tests: wiring, tuning,
  asset copy, tests, format coverage.
- Docs: README, `docs/architecture/runtime.md`, status, ADR 0008.

No dependency was added or changed; Jolt raycasts reuse the reviewed pin. `weapon.cfg` is versioned
engine data (required fields, canonical-root containment, 4096-byte bound, strict ranges); unknown
versions are rejected, not migrated. Targets use stable integer ids, never pointers. No raw-memory
serialization or fake combat stub is introduced.

## Commands and results

```powershell
scripts\build.cmd windows-debug --gpu-tests
scripts\build.cmd windows-release --gpu-tests
python scripts/check-format.py
```

Debug and Release each pass **9/9 CTest suites**. Formatting passes with clang-format 20.1.8. No
warning was waived; the full formatter now covers `gameplay`. `integration.player` uses actual Jolt
contacts and raycasts to assert:

- Spawn has three living targets and a full 30-round magazine; one leveled shot produces exactly one
  shot and one hit and reduces the center target from 100 to 75.
- One second of held fire consumes ~10 rounds and destroys the target, which dies exactly once
  (health clamped to 0, `kills == 1`).
- **R** starts a reload on the next tick; after 2 s the magazine is 30 and reserve decreased.
- Firing a magazine to empty triggers an automatic reload, which then refills to 30 from reserve
  (no manual press, no leftover shot cooldown after completion).
- Firing straight down hits the floor: one shot, zero target hits (world geometry blocks damage).
- Missing/unknown/future/invalid `weapon.cfg` and an empty target list are rejected, then recover.

Existing floor/wall/jump/fixed-step/input/tuning tests, missing shader/loader/layer/BMP failures, and
strict GPU lifecycle tests remain passing. Hosted CI has not been run.

## Actual visual evidence and native blocker

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/integration/renderer-visual-test.ps1 -Executable build/windows-debug/fps_sandbox.exe -ImagePath C:/Users/main/AppData/Local/Temp/opencode/vulkan-combat-20261004.png
```

The **1280×720 player-eye capture was inspected**: crosshair centered, three red target boards, the
graybox arena and textured objects, correct near-orange depth occlusion, center RGB 196,123,63 and
texture red range 122..196. Core/synchronization validation and shutdown were clean. The visual check's
texture sample was moved below the crosshair band so the HUD does not perturb it.

**Native input automation remains blocked** by Windows foreground focus (`desktop denied focus`), so
LMB/R feel and crosshair behavior in the live window are not scripted here. No focus bypass was added.
CPU raycasts and the rendered overlay are verified; live firing/reload requires owner confirmation.

Manual acceptance (about one minute): run `.\build\windows-debug\fps_sandbox.exe`, click, **Tab**, aim
at a red target and hold **LMB** — health in the title drops and the target darkens and then greys out;
press **R** to reload and watch magazine/reserve; fire at a wall to confirm no damage behind it.

## Costs and limitations

Scene draws rose from 10 to 13 (targets); overlay adds up to 4 crosshair draws with no vertex buffer.
No new dependency or GPU allocation per frame. Combat is single-player local: no spread, recoil,
falloff, penetration, hit regions, weapon switching or network authority. Targets are static boards;
health/ammo are numeric in the title, not drawn text or bars. Only the reference Windows/MSVC/RTX 5070
machine is verified; no Git commit/remote was created and scope documents are preserved.

Next after manual confirmation: remaining M2 polish (drawn HUD/health text, hit feedback) or begin the
M3 editor only after the playable loop is stable. No M3 or multiplayer delivery is claimed here.
