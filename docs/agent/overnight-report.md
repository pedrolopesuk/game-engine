# Overnight report - 2026-10-07

Everything below is on `main` (pushed, `070ef7d`). Every slice passed the same gate before merge:
`scripts\build.cmd windows-debug` + `windows-release` (all tests), clang-format 20.1.8 check,
`git diff --check`; renderer and final merges also ran `--gpu-tests` (latest: 32/32 Debug,
32/32 Release, 34/34 GPU).

## Landed

| Area | Commit | Issue | ADR |
| --- | --- | --- | --- |
| M4.6 navigation, M4.7 bots, M4.8 packaged sandbox | 2777082, 25fe46e, dfefb93 | - | 0016-0018 |
| Property reflection | dba18c8 | #5 | 0019 |
| Static module registration | 58b6747 | #7 | 0020 |
| Versioned document migration | 45798c8 | #6 | 0021 |
| Editor transactions | 5453fd4 | #8 | 0022 |
| Asset editor host + command palette | 98eac7f | #9 | 0023 |
| Asset registry | a10eea4 | #10 | 0024 |
| Gameplay tags + data tables | 9891ca0 | #17 | 0025 |
| Audio mixer buses | fce9490 | #38 | 0026 |
| Physics queries, materials, joints | 6883ba4 | #42 | 0027 |
| Animation graph runtime | 4b3fb97 | #32 | 0028 |
| Content browser search/collections/rename | 86733ac | #11 | 0029 |
| Visual scripting runtime | c2e67ca | #18 | 0030 |
| Frame-lifetime retirement, frame graph, HDR + post | c4ab95a..70d79f2 | #24, #28 | 0031, 0032 |
| Input framework (actions, contexts, rebinding) | 4f57838 | #16 | 0033 |
| Scene v8: collider physics data + World Settings | 4ce213b | - | 0034 |
| Script/animation graph assignment to Game Objects | d293339 | #18, #32 | 0035 |
| Editor UX: context menus, Build menu, toolbar/footer, palette categories, pick/gizmo fixes | f99b623, 5b35493, 4ce213b | - | - |

All ADRs 0019-0035 are **Proposed** and need human review. Numbers were renumbered sequentially
when the parallel branches merged.

## Pending human checks

1. Editor Play: shoot the training target - it must react as before (now driven by its
   ScriptComponent). Add a Script component in the Inspector and pick a `.fpsgraph`.
2. Sandbox: WASD, Space, Shift, mouse look under the new input framework; gamepad untested.
3. Native editor visual test `-ExerciseBlueprintWorkflow`: Damage drag edit missed in two agent
   runs (likely fixed coordinates or monitors off) - rerun with a monitor on.
4. M4.5 audible check and M4.7 bot behaviour in a native window.
5. World Settings post-process: changes the scene only, not HUD/editor UI.

## Known limitations / follow-ups

- Data-table writer prints `max_digits10` floats (`0.12` -> `0.119999997`); switch to shortest
  round-trip `std::to_chars`.
- `projects/fps-editor/main.cpp` is still ~5k lines; only menus/outliner/content browser are split.
- `--bind` replaces all bindings of an action, including gamepad alternatives.
- Uncommitted shadow/lighting draft (`engine/renderer/lighting.*`) in `../game-engine-rg` -
  unbuilt; finish or discard.
- GitHub Project board not created (token lacks `project` scope).
- Your local edit to `projects/fps-sandbox/assets/bot-tuning.fpstable` is left uncommitted.
