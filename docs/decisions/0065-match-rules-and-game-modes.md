# ADR 0065: Generic match rules, teams, respawn policy and HUD

- Date: 2026-10-16
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Issue: #15 (genre-agnostic gameplay framework), follow-up to ADR 0057
- Supersedes: nothing; extends the `.fpsgamemode` and GameState/PlayerState model of ADR 0057

## Context

ADR 0057 gave a GameMode a Pawn, controllers, a respawn enable/delay/count and one global score
per controller. A second genre needs more than that: teams with friendly-fire rules, a match that
moves through warmup, rounds and an end, win conditions, per-team spawn points and wave respawn,
and a scoreboard and kill feed that read the match. None of this may be hard-coded to FPS.

## Decision

- **Teams.** `.fpsgamemode` lists teams as repeated `team "<name>" r g b a <max players>
  <friendly fire 0|1>` records (at most 8 teams, names unique). The team's position is its id. An
  empty list is free-for-all: every player is team 0 and scores individually.
- **Player and team state.** `PlayerState` records score, kills, deaths, assists, round wins, alive
  state and spawn protection time. `GameState` records team scores and team round wins. All of it is
  runtime-only and never serialized into a level.
- **Scoring rules.** `kill-score` (default 1) goes to the killer only. Assists are counted without
  score. A friendly kill is refused when the team disables friendly fire. A self-kill or an
  environmental death counts a death only. A defeated player cannot be defeated again until spawned.
- **Match flow.** `MatchFlow` is a deterministic state machine over `GameState`:
  `WaitingToStart -> Warmup (optional) -> InProgress -> RoundEnd -> InProgress ... -> MatchEnd`.
  A round ends by time limit (`round-seconds`, 0 = none) or, with `win-condition last-team-standing`,
  when one team (or one free-for-all player) is left alive among at least two contestants. The
  match ends after `round-count` rounds, when a score reaches `score-limit` (0 = none), and never
  when neither limit exists (free play). Kills and scores count only in `InProgress`.
- **Events.** Match events reach the game-mode graph through the existing UI host as
  `OnMatchStateChanged(phase)`, `OnPlayerKilled(killer, victim)` and `OnScoreChanged(player, score)`.
  Graph entry nodes use these names directly.
- **Respawn.** `respawn-mode individual` keeps the ADR 0057 delay. `respawn-mode wave` respawns a
  team's dead players together every `respawn-wave-seconds` while the round is in progress; the
  delay is not used in wave mode. `spawn-protection-seconds` starts a per-player timer on every
  spawn. PlayerStart markers carry a team tag (`player-start <0|1> <-1..7>`, -1 = any team); a team
  spawns at its own or untagged marker, falling back to any marker when none fits.
- **HUD.** `ui/match-hud.fpsui` is the starter HUD plus a round panel (phase, clock, round), a
  scoreboard (team rows, local player row, winner) and a kill feed. Widgets bind to `Match.*`,
  `Team.<n>.*` and `KillFeed.<n>` globals, published each frame by the runtime from `GameState`
  (`gameplay::matchHudValues`). Widgets never show a raw `{Variable}` while a match runs.
- **Shipped templates.** `game-modes/deathmatch.fpsgamemode`, `team-deathmatch.fpsgamemode` and
  `elimination.fpsgamemode` are plain data (format v5) that select their rules, teams, respawn and
  HUD. The FPS and Third Person modes stay on their v1 files.

## Serialization and migration

- `.fpsgamemode` is now `fps-game-mode 5`. v2 adds the AI fields. v3 adds `kill-score` and the
  repeated `team` records. v4 adds the match flow fields (`warmup-seconds`, `round-count`,
  `round-seconds`, `round-end-seconds`, `score-limit`, `win-condition`). v5 adds `respawn-mode`,
  `respawn-wave-seconds` and `spawn-protection-seconds`. Every older version migrates in memory with
  omitted fields at their defaults, so v1 and v2 modes are free-for-all, open-ended, with
  individual respawn and no protection.
- Scene is **v22**. `player-start` gains a team tag. v21 documents migrate in memory to any team
  (`-1`). Older scenes pass through the same step.
- `ui/match-hud.fpsui` is a normal `fps-ui 1` file. Nothing else in the UI format changed.

## Consequences

- Legacy projects keep their behavior. A legacy mode has no teams and no limits, so its match flow
  never ends and its scores accrue as before. Scenes without team tags spawn where they did.
- The rules are generic. FPS only supplies the Pawn, weapon and HUD content.
- The editor Play loop does not run the match flow yet, so editor Play has no match rules, HUD or
  team spawns. Sandbox Play runs them.
- The starter runtime has one bot host and no player-damage path. Every player death is
  environmental, which is recorded with no killer. Player-versus-bot kills count only when the
  player kills the bot. Elimination and Team Deathmatch therefore cannot be won by a real fight in
  the starter project yet.
- Spawn protection is a state query (`MatchFlow::isProtected`). No combat code consumes it yet
  because the starter runtime has no damage path to protect against.

## Limitations (not in this slice)

- Bots filling Elimination slots: the runtime spawns one bot. Multi-bot spawning and team assignment
  of AI controllers are the next step.
- Editor authoring: team records, respawn mode and PlayerStart team tags are file-authored. The
  Inspector and the Game Mode form do not expose them yet.
- Editor Play: the match flow, team spawning and HUD are sandbox Play only.
- Round-start and wave respawn for the local player run through the sandbox respawn path. Other
  players do not exist in the starter runtime to respawn.

## Verification

- Debug, Release and Release `--gpu-tests` pass with CTest all green (57 and 59 tests).
- Automated tests cover `.fpsgamemode` v1 to v5 migration and round-trip, team validation, team
  join balance, friendly fire, kill scoring and assists, match flow (warmup, time limit, score limit,
  elimination, draw), wave and spawn-protection timing, team PlayerStart selection, Scene v21 to v22
  migration of PlayerStart tags, HUD value binding and clock/feed formatting, `ui/match-hud.fpsui`
  structure, and the three shipped templates loading and starting their flow.

## Pending human verification

- Launch the sandbox, choose Deathmatch and Team Deathmatch from World Settings, and verify the
  warmup countdown, the round clock, the scoreboard rows, the kill feed and the winner text. The
  automated tests check the values, not the rendered layout.
- Confirm the scoreboard rows collapse when hidden and that the HUD does not overlap the starter
  crosshair or health text at 1920x1080 and at a smaller window size.
- Review the team record format, the wave and protection semantics, and the migration policy.
