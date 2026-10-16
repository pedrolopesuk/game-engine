# ADR 0067: Death flow, held bot weapons, the flicker fix and the Deathmatch bot tree

- Date: 2026-10-16
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Follows: ADR 0065 (match rules and bots), ADR 0059 (behavior trees), ADR 0052 (character assets)

## Context

Four problems came out of real editor Play in Deathmatch: bot Mannequins flickered, bots held no
weapon, a defeated player just got the next frame of the world, and the bots stood around instead of
playing the map.

## 1. The flicker (root cause)

`Scene::worldTransform()` returned `decompose(matrix)` even for a root entity. The decomposition of
a rotation matrix is not unique: a yaw of -2.2 rad came back as the equivalent triple
`(pi, -0.9, pi)`. Editor Play updated each bot with a read-modify-write: read the world transform,
set `rotation.y = yaw`, write it back. After the first frame the stored rotation was `(pi, yaw, pi)`,
which is a different orientation, and the next read changed the triple again, so the Mannequin
alternated between orientations frame after frame (side view, back view, a mix of both in a capture).
Draw lists, animation poses, GPU slots and entity counts were all verified correct; only the
transform alternated.

Fixes: a root entity's world transform is its own transform (no decomposition), and Play writes the
whole rotation `{0, yaw, 0}` for bots and the pawn. A regression test (`scene-tests`) reads and writes
a yaw of -2.2455 repeatedly and expects the same Euler triple every time. The bots also faced away
from the player: the mesh's rest forward is +Z while a pawn yaw has forward -Z, so the visual yaw is
`yaw + pi` (`botMeshYaw`); this is fixed as well.

## 2. Held bot weapons

- `.fpschar` is `fps-character 2`. It names the weapon a non-player body holds (`held-weapon`, empty =
  the project's default weapon), the skeleton joint it is attached to (`weapon-socket`, default
  `DEF-hand.R`), and an offset and rotation (`weapon-socket-offset`, `weapon-socket-rotation`).
  `weapon-socket-mode aim` points the weapon where the bot aims (yaw and pitch toward the player) with
  its own grip socket on the joint; `joint` takes the joint's orientation (an Unreal-style socket
  attach) plus the socket rotation. v1 migrates with the defaults.
- `gameplay/fps/held-weapon.*`: `loadHeldWeaponRig` (character + weapon + mesh + joint lookup, with
  diagnostics), `placeHeldWeapon` (pure: pose + body transform + aim -> weapon entity, muzzle and
  ejection port in world space) and `HeldWeaponSet` (all bots of a squad, placed after
  `animationSystem.advance` so the weapon follows this frame's pose). `AnimationSystem::pose()` exposes
  the pose that `deform()` skins with.
- Bot shots now leave the weapon's muzzle (tracer, flash and sound origin). An engaging bot plays the
  character's `aim-clip` when standing (`botClipFor`). Editor Play and the sandbox share all of it.

## 3. Death flow (Unreal-style, data-driven)

- `.fpsgamemode` is v7: `respawn-trigger auto|manual`, `death-screen-widget`, `death-fade-seconds`,
  `death-camera still|orbit-killer`, `death-camera-distance`, `death-camera-orbit-speed`. The existing
  `respawn-mode individual|wave` keeps its meaning (when a team respawns), so the new field is named
  `respawn-trigger` rather than reusing it. v1-v6 migrate with the legacy behavior (automatic, no
  screen, still camera).
- `DeathFlow` (`engine/gameplay/death-flow.*`) is a pure state machine: defeat starts a fade to black
  and the screen; the delay counts down; `auto` respawns when it ends (or on the wave); `manual` waits
  for the `respawn` input action after the delay; no respawn left shows "Waiting for the next round".
  The screen fades back out after the respawn. `deathCamera` keeps the fallen camera or orbits the
  killer's feet (distance and speed are data).
- `ui/death-screen.fpsui` (shipped, built on the `.fpsui` system) shows "ELIMINATED", "Killed by
  {Death.KilledBy}", "Respawning in {Death.Seconds}", "Respawn available in {n}" and "Press F to
  respawn". `.fpsui` gained the `opacity` binding (render opacity 0..1) for the fade. `GameUi` shows the
  widget on top of the HUD (`setDeathScreen`); the apps publish the `Death.*` globals.
- Input: new action `respawn` (F, gamepad North). While a defeat is on screen the legacy Reset restart
  on F is masked, so F respawns instead of restarting the level. A defeated player cannot move or
  fire (Player already ignores both) and looking around is replaced by the death camera.
- Shipped modes: Deathmatch respawns automatically and orbits the killer; Team Deathmatch respawns
  manually (F); Elimination shows the screen and waits for the next round.

## 4. Deathmatch bot tree

Everything is data (`ai/bot-deathmatch.fpsbt` + `.fpsbb`, named by the modes' `default-behavior-tree`
and `default-blackboard`); the editor's BT debugger shows the live branch.

- `.fpsbt` is v2: node types `FindRandomLocation`, `FindCoverLocation`, `FindStrafeLocation`,
  `ReloadWeapon`; `memory 1` on a `Sequence`; `repath-distance` on `MoveTo`. v1 migrates.
- Runtime fixes the tree needed: a Sequence with memory resumes at the running child; a Selector that
  switches branch aborts the old one (keeping cooldowns); `MoveTo` fails when no path exists, re-paths
  when the destination moves and fails when the mover is stuck for 1.5 s; the bot always moves when
  the tree says so (it used to move only with a target).
- Host (`Bot`) feeds the blackboard: `CanSeeTarget` (held for the reaction time so a flickering line
  of sight does not flip the tree), `HealthRatio`, `SecondsSinceDamage`, `AmmoRatio`, `Reloading`,
  `HasLastKnown`/`LastKnownLocation` (set when sight is lost, when a shot is heard, when the bot is hit).
  The player's shots are noise (hearing range = perception range), damage reveals the attacker.
- Priorities: reload in cover; retreat to cover when hurt; dodge sideways when hit; engage (strafe and
  keep the preferred range, line of sight kept, aim and fire in parallel); investigate the last known
  position; roam to random navmesh points that are far from where the bot has just been.
- `NavigationSystem` gained `nearestPoint`, `randomPoint` and `walkableArea`. The starter navmesh
  covers the arena (tests assert area, extent, corner reachability and random point spread).
- Bots roam during warmup and between rounds (the player is not a target outside `InProgress`).

## Consequences

- Legacy modes keep their behavior: `bot-slots 0` still uses `ai/bot-combat.fpsbt` (its Seek branch is
  now gated on `HasTarget`), v1 files migrate, F restarts the level outside a death flow.
- Not done: bot-versus-bot fighting, per-bot weapon choice beyond the character asset, a sandbox
  automated run (it shares the code paths and compiles; visual check pending).

## Verification

- Tests: `gameplay.death-flow` (v6->v7 migration, validation, templates, state machine, camera, widget
  bindings), `gameplay.held-weapon` (socket math on the real mannequin, v1->v2, ids and muzzles),
  `gameplay.ai` (BT v2 format, Sequence memory, abort, navigation tasks, MoveTo robustness, reload,
  shipped assets), `gameplay.bot-behavior` (navmesh coverage, roaming over 25 areas, engage and strafe,
  last known position, hearing, damage sense, cover, reload, no frozen bot), `scene-tests` (root
  transform regression).
- Editor captures at 10 consecutive frames showed the alternating orientation before the fix and stable
  bounding boxes after it.

## Pending human verification

- Watch bots in a long Deathmatch (roaming, strafing, cover, reload) for odd moments near props.
- Check the death screen look at other resolutions, the F prompt and a gamepad North press, and the
  orbit camera around a moving killer; run the sandbox with the same modes.
