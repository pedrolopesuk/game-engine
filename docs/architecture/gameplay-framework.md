# Gameplay framework: generic first, FPS as first consumer

Issue #15 builds on the ownership boundaries in ADR 0056. `engine/gameplay/` owns shared player
composition, movement policy, possession, game rules, camera policy and generic gameplay script
bindings. `gameplay/fps/` remains responsible for FPS combat, bots, recoil, weapon feedback and
first-person character presentation.

## Runtime vocabulary

- **Pawn**: a Scene entity whose `.fpsobj` composes Character, Camera and Movement components. The
  entity id is stable for the lifetime of that Scene instance.
- **Character**: a Pawn configured with an engine CharacterVirtual capsule and optional skeletal
  presentation. Its authored capsule radius/height are applied to the physics world.
- **Controller**: PlayerController or AIController. Possession stores a validated Scene entity id;
  unpossess clears it.
- **GameMode**: validated `.fpsgamemode` rules and default classes. It resolves and validates its
  Pawn Blueprint, then creates a transient Pawn entity at PlayerStart (or the legacy default spawn).
- **GameState / PlayerState**: runtime-only match state and per-controller score/team values. The
  framework does not serialize transient match results into a level.
- **Camera Manager**: shared first-person, third-person spring-arm, top-down and orbit policies.
  Third-person camera placement sweeps a sphere from the target to the desired arm endpoint.
- **CharacterMovement**: converts input intent and `.fpsmove` tuning into fixed-step movement
  commands. `physics::World` remains the collision solver and applies the configured capsule, slope,
  step and gravity values.

`GameMode::spawnDefaultPawn` and `GameMode::respawn` use `ResourceManager` and a copied Scene while
validating; failed Blueprint/resource resolution leaves the authored Scene and controller unchanged.
PlayerStart selection is deterministic: lowest stable entity id first. Respawn obeys the authored
enable flag, delay and maximum-respawn count (`-1` means unlimited).

## Match rules (ADR 0065)

- **Teams**: `.fpsgamemode` `team` records define teams by position. A PlayerState's `team` is its
  index. Free-for-all keeps every player on team 0 and scores individually. Friendly fire is per team.
- **MatchFlow** (`engine/gameplay/match-flow.*`) advances `GameState.phase` through WaitingToStart,
  Warmup, InProgress, RoundEnd and MatchEnd. Kills and scores count only while InProgress. A round
  ends by time limit or by last-team-standing; the match ends after `round-count` rounds or at the
  score limit. Without either limit a match is free play.
- **Events** for the game-mode graph: `OnMatchStateChanged(phase)`, `OnPlayerKilled(killer, victim)`,
  `OnScoreChanged(player, score)`. The sandbox also publishes match globals to the HUD each frame.
- **Respawn**: individual mode waits `respawn-delay`; wave mode respawns a team's dead players on each
  `respawn-wave-seconds` event. Spawn protection starts on every spawn. `selectPlayerStart` picks a
  PlayerStart tagged for the team, then an untagged one, then any marker.
- **HUD and events**: `gameplay::MatchPresenter` builds graph events, the kill feed and the `Match.*`,
  `Team.<n>.*` and `KillFeed.<n>` globals. Sandbox and editor Play both use it; `ui/match-hud.fpsui`
  binds the globals.
- **Damage and bots**: `Player::applyDamage` (invulnerable and defeated players take none). A `Bot`
  perceives the player's capsule through `setPlayerTarget` and reports shots that land. `BotSquad`
  runs one bot host per `bot-slots` member with team friendly fire; the legacy starter bot is kept
  unchanged for modes without bot slots.

## Make a new genre

1. Create a Pawn Blueprint (`.fpsobj`) with one Character, Camera and Movement component. Add a
   Mesh/Animation component when the genre needs an animated third-person body. Point Movement to a
   `.fpsmove` asset; choose Walk, Fall, Fly or Swim. Keep weapon/combat components out of genres that
   do not use them.
2. Create a GameMode (`.fpsgamemode`) that names that Pawn, its Player/AI Controller class, HUD
   Widget, camera mode and respawn policy. The GameMode must reference a valid Pawn Blueprint.
3. Place a PlayerStart in the level. In the editor use **Create > Player Start**; move/rotate it like
   another actor. The viewport icon remains selectable even though the marker has no render mesh.
4. In World Settings > Gameplay choose a per-level GameMode override, or set `default-game-mode` in
   `project.fpssettings`. Empty World Settings override means project default.
5. Add genuinely genre-specific behavior in a consumer module. Reuse Controller possession,
   CharacterMovement, GameState and Camera Manager; do not put shared systems under
   `gameplay/fps/`.

The shipped `game-modes/fps.fpsgamemode` is the first template. It selects the FPS Pawn Blueprint,
which composes the mannequin, first-person camera, shared FPS movement tuning and the existing
WeaponComponent data. FPS hitscan and presentation remain in `gameplay/fps/`.

The proof mode `game-modes/third-person.fpsgamemode` selects a second Pawn Blueprint using the same
mannequin GLB, idle clip, third-person spring-arm camera and shared walk/jump movement. It has no
WeaponComponent and its `.fpsmove` uses the same legacy-compatible movement values. Open
`projects/fps-sandbox/scenes/third-person-test.fps` in the editor; its World Settings override picks
the Third Person GameMode.

## Script natives

`makeGameplayBindings` registers typed runtime calls: `Possess`, `Unpossess`, `GetPlayerPawn`,
`GetPlayerController`, `SpawnActor`, `SetViewTarget`, `SetCameraMode`, `Respawn`, `GetScore` and
`SetScore`. Bindings use the active runtime Scene, ResourceManager, Controller, GameState and camera
mode through `GameplayScriptContext`; invalid entity ids/classes return false or zero, and actor
spawn resolves the requested Blueprint before mutating the world.

## Data and migration boundaries

See `file-formats.md` and ADR 0057 for `.fpsgamemode` v1, `.fpsmove` v1, `.fpsobj` v8, Scene v20 and
`project.fpssettings` v2. Scene and project migration is in-memory; save writes only the current
version. Movement uses 60 Hz fixed simulation through the existing physics CharacterVirtual. The
FPS tuning asset uses zero acceleration/deceleration to preserve direct legacy input response, and
the automated trajectory regression compares legacy and component commands at every tick.

Intentional limits: no multiplayer, character animation authoring, general-purpose state machine,
visual scripting editor for gameplay graphs, arbitrary component reflection or advanced bot
framework is introduced here. The current framework provides real runtime consumers and data
assets rather than empty interface placeholders.
