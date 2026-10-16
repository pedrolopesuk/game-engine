# ADR 0065: Generic match rules, teams, respawn, bots and match HUD

- Date: 2026-10-16
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Issue: #15 (genre-agnostic gameplay framework), follow-up to ADR 0057
- Supersedes: nothing; extends the `.fpsgamemode` and GameState/PlayerState model of ADR 0057

## Context

ADR 0057 gave a GameMode a Pawn, controllers, a respawn enable/delay/count and one global score per
controller. A second genre needs teams with friendly-fire rules, a match that moves through warmup,
rounds and an end, win conditions, per-team spawn points and wave respawn, a scoreboard and kill feed
that read the match, AI opponents that fight the player, and a player that can take damage. None of
this may be hard-coded to FPS.

## Decision

- **Teams.** `.fpsgamemode` lists teams as repeated `team "<name>" r g b a <max players>
  <friendly fire 0|1>` records (at most 8, unique names). A team's position is its id. An empty list is
  free-for-all: every player is team 0 and scores individually.
- **Player and team state.** `PlayerState` records score, kills, deaths, assists, round wins, alive state
  and spawn protection time. `GameState` records team scores, team round wins and the match phase.
  All of it is runtime-only and never serialized into a level.
- **Scoring.** `kill-score` (default 1) goes to the killer. Assists count without score. A friendly kill
  is refused when the team disables friendly fire. A self-kill or environmental death counts a death. A
  defeated player cannot be defeated again until spawned.
- **Match flow.** `MatchFlow` is a deterministic state machine over `GameState`:
  `WaitingToStart -> Warmup (optional) -> InProgress -> RoundEnd -> InProgress ... -> MatchEnd`. A round
  ends by time limit (`round-seconds`, 0 = none) or, with `win-condition last-team-standing`, when one
  team (or one free-for-all player) is left alive among at least two contestants. The match ends after
  `round-count` rounds, at `score-limit` (0 = none), and never when neither limit exists (free play).
  Kills and scores count only in `InProgress`.
- **Events and presentation.** `MatchPresenter` (engine) turns flow events into game-mode graph events
  (`OnMatchStateChanged(phase)`, `OnPlayerKilled(killer, victim)`, `OnScoreChanged(player, score)`),
  keeps the kill feed and builds the HUD globals (`Match.*`, `Team.<n>.*`, `KillFeed.<n>`). Sandbox and
  editor Play both use it, so they report the same events and values.
- **Respawn.** `respawn-mode individual` keeps the ADR 0057 delay. `respawn-mode wave` respawns a team's
  dead players together every `respawn-wave-seconds` while the round is in progress. Spawn protection
  (`spawn-protection-seconds`) starts a per-player timer on every spawn. PlayerStart markers carry a team
  tag (`player-start <0|1> <-1..7>`, -1 = any team); a team spawns at its own or untagged marker, falling
  back to any marker when none fits.
- **Player damage.** `Player::applyDamage` removes health (rounded up) and defeats the player at zero. A
  defeated or invulnerable player takes nothing. Bots shoot the player: `Bot` perceives the player's
  capsule and fires at it; a shot that enters the capsule before blocking geometry or weapon range lands
  and reports its damage in `BotFrame`. Spawn protection blocks the damage, not the shots. A defeat is
  attributed to the bot that landed the last damage; a fall out of the arena has no killer.
- **AI bots.** `bot-slots` (GameMode v6, 0..8) fills slots with AI opponents. `BotSquad` owns one `Bot`
  host per member. Each bot drives its own body with its own physics, perception and weapon. Other bots'
  bodies stay as obstacles but are not targets, so match bots fight the player only (they ignore scene
  targets such as training dummies). A bot obeys friendly fire against the player's team. A bot whose target the player drops is defeated, stops
  firing and is reported as a kill. Round start resets every bot to its spawn and returns the player to
  its spawn with a fresh health total.
- **Bot bodies, look and respawn (Play fix).** `spawnBotSquadMembers` builds the slots for both editor
  Play and the sandbox. Each slot is two entities: `Bot_N`, the starter-bot Blueprint instance (skinned
  Mannequin from the project's `.fpschar`, Idle/Walk clips, no collision) and `Bot_N_Hit`, a query-only
  capsule tagged with the bot's target id. The player's physics world follows the bot every frame
  (`moveSquadBody`), so shots hit and defeat it where it stands. A defeated bot is hidden and its hit
  volume removed (it neither blocks shots nor fires). It respawns by the Game Mode's rules: respawn
  enabled and maximum respawns, `respawn-delay` (individual) or `respawn-wave-seconds` (wave), a team
  PlayerStart rotated per respawn, and `spawn-protection-seconds` (hit volume absent while protected).
  The apps revive the target in the player's Combat and tell the match flow. Slots that share a spawn
  fan out 1.5 m. Bot shots draw the weapon's tracer, muzzle flash and fire sound
  (`WeaponFeedback::playRemoteShots`; verified in an editor window capture). `applyBotSquadFrame` is the
  one path where a squad frame reaches the Player and the match flow (damage with spawn protection, bot
  kills, bot respawns); editor Play and the sandbox both call it, and the long-run test drives it for
  tens of seconds. Bot accuracy comes from `aim-error-degrees` in the bot tuning table (6 degrees: 30-55
  percent of shots hit a standing player at 6 m); the capsule hit test had a sign error that made it
  about 10 percent. Presentation is smoothed: speed and heading from displacement over time, Walk/Idle
  hysteresis, and a 540 degrees/s turn limit, so the Mannequin neither flickers nor spins. The editor
  HUD now shows player health. Editor Play logs `subsystem=bot event=state` (state, target,
  line of sight, distance, shots, hits, reason-not-firing) about twice a second per bot.
- **Follow-up (ADR 0067).** Bot visuals flickered because a root entity's world transform was
  re-decomposed into a different Euler triple (and faced away from the player); that is fixed at the
  source. Bots now hold the character's weapon on its socket joint and shoot from its muzzle, roam the
  navmesh, investigate noises and last known positions, take cover, reload and strafe through the data
  tree `ai/bot-deathmatch.fpsbt` (named by `default-behavior-tree`). `.fpsgamemode` is v7 (death flow:
  `respawn-trigger`, death screen widget, fade, death camera). Bots roam while the match is not
  `InProgress`.
- **Legacy.** `bot-slots 0` (every legacy mode and the FPS and Third Person starters) keeps the single
  starter bot exactly as before: it never shoots the player and is not defeated by the player's shots.
- **Editor.** The `.fpsgamemode` editor lists teams (name, colour, max players, friendly fire, reorder,
  add, remove, up to 8) and edits Respawn Mode, wave interval, spawn protection, warmup, rounds, limits,
  win condition, kill score and bot slots through the schema form. Details lists a PlayerStart's
  Spawn Team (Any team or Team 1 to 8).
- **Shipped templates.** `game-modes/deathmatch.fpsgamemode` (3 bots), `team-deathmatch.fpsgamemode` (4
  bots) and `elimination.fpsgamemode` (4 bots, last-team-standing, 5 rounds) are data (format v6) and use
  `ui/match-hud.fpsui`. The FPS and Third Person modes stay on their v1 files.

## Serialization and migration

- `.fpsgamemode` was `fps-game-mode 6` here and is now v7 (ADR 0067, death flow fields). v2 adds AI fields. v3 adds `kill-score` and `team` records. v4
  adds the match flow fields. v5 adds respawn mode, wave interval and spawn protection. v6 adds
  `bot-slots`. Every older version migrates in memory with omitted fields at their defaults: v1 and v2
  modes are free-for-all, open-ended, individual respawn, no protection, no bots.
- Scene is **v22**. `player-start` gains a team tag. v21 documents migrate in memory to any team (`-1`).
  Older scenes pass through the same step.
- `ui/match-hud.fpsui` is a normal `fps-ui 1` file. Nothing else in the UI format changed.

## Consequences

- Legacy projects keep their behaviour: no teams, no limits, no match-bot fights, one starter bot as
  before. The starter's Play is unchanged unless a mode sets `bot-slots`.
- The rules are generic. FPS supplies the Pawn, weapon and HUD content only.
- The starter runtime has one player controller and bots fight only that player. Bot-versus-bot combat is
  not modelled; bots that share a team are simply not hostile to the player.
- Bots respawn by the Game Mode rules (see Bot bodies); a new round restores every bot.

## Limitations (not in this slice)

- Bots do not fight each other (still true after ADR 0067). Team Deathmatch and Elimination are player-versus-bot only.
- Bot-versus-bot, and wave respawn is approximated per bot (one wave length after its defeat).
- Spawn-team positions are chosen once per Play session per bot; markers are not re-picked each round.
- Editor authoring of wave and team values is through the schema form and the team list; there is no
  visual preview of teams in the viewport.

## Verification

- Debug, Release and Release `--gpu-tests` pass with CTest all green (57 and 59 tests).
- Automated tests cover `.fpsgamemode` v1 to v6 migration and round-trip; team validation; join balance;
  friendly fire; kill scoring and assists; match flow (warmup, time limit, score limit, elimination, draw);
  wave and protection timing; team PlayerStart selection; Scene v21 to v22 migration; HUD value binding
  and formatting; `ui/match-hud.fpsui` structure; the shipped templates; the bot's player target
  (a bot lands shots on a visible player capsule, none when inactive, a lethal hit defeats the player);
  `Player::applyDamage`; `BotSquad` (hostile damage, friendly fire silence, defeat and reset).

## Pending human verification

- Launch the sandbox and the editor. Choose Deathmatch, Team Deathmatch and Elimination in World Settings.
  Check the warmup and round clock, the scoreboard rows, the kill feed, the winner text, the bots moving
  to their team spawns, bots shooting the player, the player taking damage, spawn protection blocking it,
  and a new round restoring the bots and the player. The automated tests check values and logic, not the
  rendered result or the feel of the fight.
- Confirm the scoreboard rows collapse when hidden and that the HUD does not overlap the starter
  crosshair or health text at 1920x1080 and at a smaller window size.
- Review the team record format, the wave, protection and bot semantics, and the migration policy.
