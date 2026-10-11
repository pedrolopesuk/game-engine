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

## Serialization and migration

- `.fpsbb` is `fps-blackboard 1`: a header, `name`, then repeated `key <type> "<name>"` records.
- `.fpsbt` is `fps-behavior-tree 1`: a header, `name`, then one `node` root whose `node`/`decorator`/
  `service` blocks nest and are closed with `endnode`; properties are `key value` lines. Unknown
  node types, unknown properties, duplicate keys, out-of-range values and malformed nesting are
  rejected with a line number. Round-trip and rejection tests cover both formats.
- The tree's only resource reference is the RunGraph `.fpsgraph` path; `behaviorTreeReferences`
  feeds the existing reference/dependency walker so Content Drawer and `renameMove` handle it.

## Consequences

- The hard-coded bot remains the M4.7 regression consumer; the new generic path is real and tested,
  and the shipped bot assets are the data-driven representation of the same behavior. The next slice
  can swap the M4.7 `Bot` for a `BehaviorTreeRunner` host without changing the public bot API.
- Perception is engine-owned but the host supplies line-of-sight and observables, so it has no
  physics dependency; affiliation is by integer team id.
- The behavior-tree editor, blackboard editor and live debug highlight are editor-only additions
  built on these engine types; the runtime never depends on the editor.

## Verification

- `gameplay.ai` covers blackboard round-trip/rejection/typing, behavior-tree round-trip/rejection,
  selector/sequence/parallel, condition gating, cooldown, wait, move-to steering, blackboard
  set/condition, game-mode v2 migration, perception sight/LOS/forget/hearing/damage, and running the
  shipped bot assets through the runner.
- Debug and Release CTest and Release `--gpu-tests` must stay green; formatting and `git diff
  --check` must pass.
- **Pending human verification:** open the Behavior Tree and Blackboard editors in `fps_editor`,
  author a small tree, Play and confirm the live debugger highlights the active branch; review ADR
  0059 and the `.fpsbb`/`.fpsbt` formats.
