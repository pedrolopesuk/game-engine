# ADR 0059: Generic AI — behavior trees, blackboards and AI perception

- Date: 2026-10-10
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Issue: #78 (generic AI: behavior trees, blackboards, AI perception)

## Context

M4.7 delivered a first FPS bot with a hard-coded state machine (idle, navigate, engage, defeated).
The roadmap's generic AI slice needs those behaviors to become data — a behavior tree, a typed
blackboard and a perception component — so enemies are authored like every other engine asset and
the FPS bot becomes the first consumer, not the owner, of the decision logic.

## Decision

- A new engine module `engine/ai/` (`fps_ai`) owns three generic systems and no FPS or library
  types: the Blackboard (`.fpsbb` asset + per-AI instance), the Behavior Tree (`.fpsbt` asset +
  deterministic runner), and AI Perception (sight, hearing, damage sense). Public headers use only
  engine value types (`core::Vec3`, engine-owned structs); the FPS-only "fire weapon" behavior is a
  named task supplied by the host.
- The Blackboard declares typed keys — `bool`, `int`, `float`, `vector`, `entity`, `name` — and the
  runner reads/writes them by name. Type mismatches are rejected, missing keys return typed
  fallbacks.
- The Behavior Tree is a rooted tree of composites (Selector, Sequence, Simple Parallel), decorators
  (Blackboard Condition, Cooldown, Loop, Time Limit, Is At Location, Force Success, Inverter),
  services (Update Target, Default Focus) and tasks (Move To, Wait, Wait Blackboard Time, Rotate To
  Face, Set Blackboard Value, Run Graph, Play Animation, Fire Weapon, Finish With Result).
  Decorators and services attach to a node (Unreal-style) rather than forming separate child nodes.
- The runner advances with a deterministic fixed-step tick and keeps per-AI instance memory; abort
  modes `none`/`self`/`lower-priority`/`both` mirror Unreal. A `BehaviorTreeContext` of
  `std::function` callbacks exposes movement, navigation, perception and FPS task hooks so the
  engine stays free of physics/navigation/FPS dependencies.
- `AIController` owns a Blackboard, a `BehaviorTreeRunner` and a `PerceptionComponent`; it starts the
  tree from the GameMode's default BT/blackboard and ticks it per simulation step.
- `.fpsgamemode` v2 adds `default-behavior-tree` (`.fpsbt`) and `default-blackboard` (`.fpsbb`); v1
  migrates in memory with empty values. The FPS starter ships `assets/ai/bot.fpsbb` and
  `assets/ai/bot-combat.fpsbt` reproducing the M4.7 bot's patrol/seek/engage/fire structure.
- The FPS starter bot (`gameplay/fps/bot.*`) is the first consumer: it loads those assets, injects
  its authored `BotConfig` tuning, and runs them through a `BehaviorTreeRunner` and
  `PerceptionComponent` every simulation tick. It keeps only the FPS-specific mechanics (physics
  movement, navigation path following, hitscan `Combat` fire, aim error) behind the generic
  `BehaviorTreeContext` callbacks. The M4.7 hard-coded state machine is gone.
- The editor exposes Behavior Tree and Blackboard panels (ImGui, built on `ai-editor.hpp`
  operations) with a node tree, add/remove/reorder, decorators/services, per-node Details, Content
  Drawer create/open, and a Play-time live debugger that highlights the active branch and shows the
  selected AI's blackboard values. The runtime never depends on these panels.
- Gameplay script nodes expose typed blackboard access for every key kind: `SetBlackboardBool` /
  `GetBlackboardBool`, plus `Int`, `Float`, `Vector`, `Entity` and `Name` variants.

## Addendum (ADR 0067)

`.fpsbt` is v2: `FindRandomLocation`, `FindCoverLocation`, `FindStrafeLocation`, `ReloadWeapon`,
Sequence `memory` and `MoveTo` `repath-distance`. The runner aborts a branch a Selector leaves, MoveTo
fails on unreachable or stuck movers, and the Deathmatch tree `ai/bot-deathmatch.fpsbt` uses all of it.

## Serialization and migration

- `.fpsbb` is `fps-blackboard 1`: a header, `name`, then repeated `key <type> "<name>"` records.
- `.fpsbt` is `fps-behavior-tree 1`: a header, `name`, then one `node` root whose `node`/`decorator`/
  `service` blocks nest and are closed with `endnode`; properties are `key value` lines. Unknown
  node types, unknown properties, duplicate keys, out-of-range values and malformed nesting are
  rejected with a line number. Round-trip and rejection tests cover both formats.
- The tree's only resource reference is the RunGraph `.fpsgraph` path; `behaviorTreeReferences`
  feeds the existing reference/dependency walker so Content Drawer and `renameMove` handle it.

## Consequences

- The FPS starter bot is now a data-driven host: the tree/blackboard decide, the bot executes. The
  existing M4.7 regression tests (line-of-sight, navigation route, walk-stop) pass unchanged against
  the data-driven bot because the shipped `bot-combat.fpsbt` reproduces that behavior and the host
  injects the same authored tuning.
- Perception is engine-owned but the host supplies line-of-sight and observables, so it has no
  physics dependency; affiliation is by integer team id.
- The behavior-tree editor, blackboard editor and live debug highlight are editor-only additions
  built on these engine types; the runtime never depends on the editor.

## Verification

- `gameplay.ai` covers blackboard round-trip/rejection/typing, behavior-tree round-trip/rejection,
  selector/sequence/parallel, condition gating, cooldown, wait, move-to steering, blackboard
  set/condition, game-mode v2 migration, perception sight/LOS/forget/hearing/damage, and running the
  shipped bot assets through the runner.
- `editor.ai` covers the pure `ai-editor.hpp` document operations used by the ImGui panels.
- `gameplay.framework` covers the typed Set/Get blackboard script nodes for every key kind.
- `integration.starter-project` keeps the M4.7 bot regression (line-of-sight, navigation route,
  walk-stop, reaction, aim error) passing against the data-driven `gameplay::Bot` host.
- Debug CTest **52/52**, Release CTest **52/52**, and Release `--gpu-tests` **54/54** pass;
  `clang-format` 20.1.8, `python scripts/check-format.py` and `git diff --check` pass.
- **Pending human verification:** open the Behavior Tree and Blackboard editors in `fps_editor`,
  author a small tree, Play and confirm the live debugger highlights the active branch and shows the
  selected AI's blackboard values; review ADR 0059 and the `.fpsbb`/`.fpsbt` formats.
