# AI — behavior trees, blackboards and perception

This is the generic AI runtime (issue #78, ADR 0059). It lives in `engine/ai/` and has no FPS,
physics, navigation or editor dependency; the FPS bot is the first consumer. Runtime decision logic
is authored as `.fpsbt`/`.fpsbb` text assets and driven by `AIController`.

## Pieces

| Piece | File | What it owns |
|---|---|---|
| Blackboard | `engine/ai/blackboard.*` | Typed keys (`bool`, `int`, `float`, `vector`, `entity`, `name`), the `.fpsbb` asset, and a per-AI runtime store. |
| Behavior tree asset | `engine/ai/behavior-tree.*` | The `.fpsbt` node model and versioned text parse/serialize/validate. |
| Behavior tree runtime | `engine/ai/behavior-tree-runtime.*` | Deterministic tick, per-instance memory, decorators/services/aborts and the debugger's active-branch path. |
| Perception | `engine/ai/perception.*` | Sight (radius, lose-sight radius, peripheral cone, LOS trace), hearing (noise events), damage sense, stimulus age/forget, blackboard write-back. |
| AI script nodes | `engine/gameplay/gameplay-framework.cpp` | Typed `SetBlackboardBool`/`GetBlackboardBool` plus `Int`, `Float`, `Vector`, `Entity` and `Name` variants, `RunBehaviorTree`, `ReportNoise`. |
| Behavior Tree editor | `projects/fps-editor/ai-editor-ui.hpp` | ImGui panel: node tree, add/remove/reorder, decorators/services, per-node Details, Play-time live debug. |
| Blackboard editor | `projects/fps-editor/ai-editor-ui.hpp` | ImGui panel: typed key add/remove/rename and save/revert. |

## Node reference

- **Composites** — `Selector` (first success), `Sequence` (first failure), `SimpleParallel` (main
  task plus side tasks; `finish-mode immediate|delayed`).
- **Decorators** (attach to a node) — `BlackboardCondition`, `Cooldown`, `Loop`, `TimeLimit`,
  `IsAtLocation`, `ForceSuccess`, `Inverter`. Abort mode `none|self|lower-priority|both`.
- **Services** (attach to a node, tick on `tick-interval`) — `UpdateTarget` (writes `key`,
  `source-key`, `result-key` from a perception scan), `DefaultFocus` (rotate toward `key`).
- **Tasks** — `MoveTo` (navmesh, `acceptance-radius`), `Wait`, `WaitBlackboardTime`, `RotateToFace`,
  `SetBlackboardValue`, `RunGraph` (`.fpsgraph`), `PlayAnimation`, `FireWeapon` (FPS-registered),
  `FinishWithResult`.

Tasks observe and act on the world through `ai::BehaviorTreeContext` callbacks; the host supplies
`position`, `forward`, `move`, `look`, `findPath`, `acquireTarget`, `fire`, `runGraph` and
`playAnimation`. Empty callbacks report "unsupported" for the tasks that need them.

## Making an enemy

1. Author a blackboard (`.fpsbb`) declaring the keys the tree reads/writes, e.g.
   `HasTarget`, `Target`, `TargetLocation`, `MoveSpeed`.
2. Author a behavior tree (`.fpsbt`) — a `Selector` of an `Engage` sequence (perceive, close in,
   face, fire) and a `Seek` fallback, with a `BlackboardCondition` gating the engage branch.
3. Set `default-behavior-tree` and `default-blackboard` on the `.fpsgamemode` (or choose them per
   AI controller at spawn).
4. Provide the host callbacks: a navigation `findPath`, a physics `acquireTarget` (perception scan),
   and the FPS `fire` task. `AIController::startBehaviorTree`/`tickAi` drive it per simulation step,
   or a host can run the `BehaviorTreeRunner` directly (as `gameplay::Bot` does).

The shipped starter bot is `assets/ai/bot.fpsbb` + `assets/ai/bot-combat.fpsbt`. `gameplay::Bot`
loads them, injects its `BotConfig` tuning, runs them through the runner + perception each simulation
tick, and records the running tree's asset path in its debug state; its `fire` task and the hitscan
`Combat` are the only FPS-specific pieces. The editor's Behavior Tree and Blackboard panels
(Create > AI, or double-click in the Content Drawer) edit these assets. During Play, Tools > Behavior
Tree Debugger opens the running bot's tree, and the panel prints the live bot entity and its actual
asset path. Active-node highlights (and the live blackboard) appear only while a tick is `Running`
and only when the open tree's path matches the running tree, so a same-named node in a different
asset is never highlighted by mistake.

## Perception

`PerceptionComponent::tick` takes the current observables (entity + position + team), a
line-of-sight callback and the observer pose. Hostile = a team id different from the observer's.
Stimuli age each tick and are forgotten after `forgetTime`. `reportNoise` and `reportDamage` reveal
an instigator's position; `writeToBlackboard` writes target entity / location / has-target through
configurable keys. Noise is reported through the generic `ReportNoise` script node or directly.
