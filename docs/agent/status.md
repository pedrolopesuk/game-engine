## Script arrays and ForEach (ADR 0066)

- `script::Value` gains an array (value semantics), `Type::Array` and `Type::Any` for natives, Array.Length/Get/Set/Add/Remove/Clear natives, `Op::ForEach` with Body and Completed pins. `.fpsgraph` v3 (identity migration from v2). Debug 57/57 with new array tests.
- Not done: editor palette entries for array nodes, array literals in the editor, ListView/TileView, hot reload during Play, alignment guides.

## UI Designer v2, part 13: designer copy/paste, pan and zoom (item 7, partial; ADR 0063)

- Ctrl+C / Ctrl+V copy and paste widgets through the system clipboard as a `.fpsui` fragment; pasted names are unique across the subtree, canvas pastes are nudged, pastes into a full parent are refused. Undo uses the existing edit path. Wheel zoom about the cursor, middle-drag pan, Ctrl+0 resets the view. Debug 57/57, Release --gpu-tests 59/59, format pass.
- Already present before this part: zoom field, grid snapping, coalesced drag undo, resolution presets, Ctrl+D duplicate, snapshot undo.
- Not done: hot reload during Play, alignment guides, game-resolution preview from project settings.
- Then, per owner decision: script::Array (graph version bump, Length/Get/Set/Add/Remove/Clear/ForEach), then ListView/TileView. Not started.

## UI Designer v2, part 12: User Widgets (ADR 0063)

- Nested `.fpsui` placement (UserWidget expands to an Overlay), exposed properties as instance overrides, cycle and missing-asset diagnostics, `.fpsui` v5. Debug 57/57, Release 57/57, format pass. Not started: List/Tile views (6), designer UX (7). Pending: designer check of exposed values and self-placement.

# Current implementation status

## Death flow, bot weapons, flicker fix, Deathmatch bot AI (ADR 0067, 2026-10-16)

- Flicker root cause: `Scene::worldTransform` re-decomposed a root entity's matrix, so the editor's
  read-modify-write of `rotation.y` flipped the Euler triple (`(pi, y, pi)`) every other frame; bots
  also faced away (mesh forward +Z). Fixed in the scene (root = own transform) and in Play (whole
  rotation, `yaw + pi`). Test in `scene-tests`.
- Bots hold the character's weapon on its socket joint (`.fpschar` v2: `held-weapon`, `weapon-socket`,
  mode `aim|joint`, offset, rotation), shoot from the muzzle and use the aim clip when engaging
  (`gameplay/fps/held-weapon.*`, `AnimationSystem::pose`). Test `gameplay.held-weapon`.
- Death flow: `.fpsgamemode` v7 (`respawn-trigger auto|manual`, `death-screen-widget`,
  `death-fade-seconds`, `death-camera still|orbit-killer`, distance, speed), `DeathFlow`, shipped
  `ui/death-screen.fpsui` (`.fpsui` `opacity` binding), input action `respawn` (F / gamepad North),
  editor Play and sandbox. Test `gameplay.death-flow`.
- Deathmatch bots: `.fpsbt` v2 (`FindRandomLocation`, `FindCoverLocation`, `FindStrafeLocation`,
  `ReloadWeapon`, Sequence `memory`), `ai/bot-deathmatch.fpsbt` + `.fpsbb`, navmesh queries, hearing,
  damage sense, last known position, cover, reload, roaming (also during warmup). Tests
  `gameplay.ai` and `gameplay.bot-behavior`.
- Gate: Release 62/62 (see HANDOFF for Debug), format and diff check pass. Not run: `--gpu-tests`.
- Pending human verification: see ADR 0067 (long Deathmatch, death screen look, F and gamepad, sandbox).

## UI Designer v2, parts 14-15: lists, ForEach, hot reload, guides (ADR 0063, 2026-10-16)

- List View / Tile View: pure virtualization math (`ui-list`), `.fpsui` v6 fields, layout of the
  visible rows, runtime rows from the script array via an entry User Widget, press selection
  (`OnSelectionChanged`). Designer palette entries. Tests in `ui-tests.cpp`.
- Graph tab: ForEach with Body and Completed branches (nodes after a loop live in Completed), removal
  keeps them. Array literal items are editable. Model tests in `editor-widget-designer-tests.cpp`.
- Hot reload: a saved `.fpsui` rebuilds the live instances in a running Play session (`reloadAsset`,
  `GameUi::reloadWidget`). Test `hotReloadTests`.
- Alignment guides while moving (`alignDragged`, 6 layout units), toggle in the designer toolbar.
- Debug 59/59, Release 59/59, format and diff check pass. `--gpu-tests` not run. Not committed.
- Pending human verification: list rows and selection in Play, entry widget layout, ForEach and array
  item editing in the Graph tab, hot reload while Play runs, guide look and feel.

## UI Designer v2, merge and script palette (ADR 0063 / 0066, 2026-10-16)

- Merged main (weapons ADR 0064) into the branch. Project settings v6: `default-ui-style` (this
  branch) and `loadout-item` / `damage-table` (main) both kept; migrations 3 to 5 are identity.
- Graph tab "+ Add node" lists the built-in `Array.*` natives with their pin types. Array-typed
  literal pins start empty and show their length with a Clear button. Item editing and `ForEach`
  (branching body node, needs a graph model beyond the linear chain) are not offered yet.
- Debug 59/59, Release 59/59, format and diff check pass. Not run: `--gpu-tests`, visual check of
  the palette. Not committed (merge commit only).

## UI Designer v2, part 11: widget animations and timeline (ADR 0063)

- Animation tracks, easing, `.fpsui` v4 animation blocks, runtime play/reverse/stop/seek with
  AnimationFinished, script nodes, and the designer Animation tab. Debug 57/57, Release `--gpu-tests` 59/59, format pass. Needs a visual check of the timeline.
- Not started: User Widgets (5), List/Tile views (6), designer UX (7).
## UI Designer v2, part 10: `.fpsuistyle` editor and Text style (ADR 0063, 2026-10-16)

- Style editor in its own asset window: optional fields, per-state colours and image, live preview
  over the project default style. Text widgets take a style for colour and font size.
- Debug 57/57, Release 57/57, Release `--gpu-tests` 59/59, format and diff check pass. Needs a
  visual check of the editor preview. Status: Proposed - needs human review.
- Not started: widget animations (4), User Widgets (5), List/Tile views (6), designer UX (7).


## UI Designer v2, part 6: Rich Text (ADR 0063, 2026-10-16)

- Rich Text widget with inline `<b>`, `<i>`, `<color=#hex>` markup; pure parser with unit tests.
  Bold and italic are parsed, not drawn yet (font family assets, item 3).
- Debug 56/56, Release 56/56, Release `--gpu-tests` 58/58, format pass. Status: Proposed - needs
  human review.
- Font family asset (`.fpsfont`, Inter Bold, Italic, Bold Italic): bold and italic Rich Text runs
  render. Debug 56/56, Release 56/56, Release `--gpu-tests` 58/58, format pass. Needs a visual check.
- Rich Text layout measures bold and italic runs in their faces. `.fpsuistyle` format, parser,
  writer and state resolution with tests. Debug 56/56, Release 56/56, `--gpu-tests` 58/58.
- Button style reference and project default style applied (ADR 0063 part 9). Debug 57/57, Release
  59/59 with --gpu-tests. Not started: editing styles in the designer (item 3 remainder), animations (4), User Widgets (5), List/Tile views (6),
  designer UX (7).

## UI Designer v2, part 1: render transform and clip to bounds (ADR 0063, 2026-10-16)

- Per-widget render transform (translation, scale, shear, angle, pivot) applied after layout;
  hit testing follows the transformed shape; children inherit it. Runtime canvas only.
- Clip To Bounds: triangle clipping in the geometry canvas and hit-test clipping. No renderer change.
- `.fpsui` version 3 with identity migrations from v1 and v2. Tests in `tests/unit/ui-tests.cpp`.
- Gates: Debug 56/56, Release 56/56, format check and `git diff --check` pass. Release
  `--gpu-tests` not run. Status: Proposed - needs human review.
- Scroll Box (item 1, first widget): offset clamp, wheel (editor Play), focus scrolling, scrollbar
  drawing, clipping. Debug 56/56, Release 56/56, format pass.
- Scroll Box: sandbox wheel routing and thumb drag added. Uniform Grid and Grid panels added.
  Debug 56/56, Release 56/56, format pass.
- Wrap Box, Widget Switcher, Named Slot, Throbber added. Debug 56/56, Release 56/56, format pass.
- Editable Text and Editable Text Box with a UTF-8 edit model, clipboard hook and events. Sandbox
  text input (window text events), click-to-place caret and hint text added. Debug 56/56,
  Release 56/56, format pass. Needs manual sandbox check.
- Not started: Rich Text, styles/fonts assets, animations, User Widgets, list/tile views, designer
  UX.
## Weapons part 3: grenades, damage types, feedback audio, pickups (ADR 0064, 2026-10-16)

- Projectiles run in `Player` (pool of 64): a projectile weapon spawns a round through `Combat`'s
  delivery hook. A projectile with a fuse is a grenade: holding fire cooks the fuse, releasing throws
  with the remaining fuse, and a cook that reaches the fuse throws with a minimal fuse. Fused rounds
  bounce harmlessly and rest on surfaces with no bounces left; unfused rounds detonate on impact.
  `throwArcPreview` predicts the cooking arc (stops at the first surface).
- Damage: `.fpsdamage` multipliers (target and player per type) apply to hitscan, projectile and radial
  damage through `Combat::setTargetDamageScale`; player damage goes through one typed
  `Player::applyDamage(amount, type)`; `Player::incomingScale` reports the player multiplier.
- Graph events: `OnDamaged(amount, type)` and `OnDefeated` on the target or player entity graph.
- Feedback audio: `.fpsobj` v11 `equip-sound`, `holster-sound`, `throw-sound`; projectile
  `impact-sound` plays on impact and detonation. Routed through `WeaponCue`s in `PlayerFrame` and
  `WeaponFeedback`.
- Pickups: generic `PickupSystem` (radius and delay). Player drops the equipped weapon, collects
  weapons back (or any known weapon), auto-raises a weapon collected with an empty hand.
- Project settings v4 `loadout-item` replaces the hardcoded starter loadout; v5 `damage-table`.
- Visible and usable (part 4): projectiles, the cooking throw arc and world pickups render as
  built-in cubes in sandbox and editor Play (`gameplay/fps/world-markers`). Drop is bound to G / pad
  east (`drop` action). `.fpsobj` v12 `pickup` component places a collectable weapon from any
  blueprint (`gameobjects/rifle-b-pickup.fpsobj`, `gameobjects/frag-grenade-pickup.fpsobj`); placed
  pickups return after Reset. Procedural CC0-style equip, holster and throw cues ship under
  `audio/cues/weapon-*.fpscue`. A frag grenade (`items/frag-grenade.fpsitem`) is available from its
  pickup and is not in the default loadout. The asset validator reports 0 issues on the sandbox
  (it previously skipped items, projectiles and ammo). `gameplayGraphEvents()` catalogs graph events.
- Not done: no graph palette exists in the editor, so the catalog is documentation only; pickup
  placement is through the blueprint (no dedicated Create-menu entry); project settings repeated
  fields draw through the existing picker list (checked in code, not visually).
- Pending human verification: grenade throw and cook feel, arc readability, marker and pickup
  visibility in Play, equip/holster/throw audio levels, drop key feel, and the Project Settings panel.

## Generic weapons, damage and projectiles (ADR 0064, 2026-10-16)

- `.fpsammo` (`fps-ammo 1`) and `.fpsprojectile` (`fps-projectile 1`) are new schema-driven text
  assets with round-trip/rejection tests, ResourceManager identity, AssetRegistry validation and
  editor Create/Details/Content Drawer authoring through the existing generic gameplay-asset windows.
- `engine/gameplay/damage.*` adds generic point/radial damage application with
  `(1 - d/radius)^falloff` radial falloff and deterministic damage events.
- `engine/gameplay/projectiles.*` adds a fixed-capacity pool of point ballistic states advanced over
  `physics::World` raycasts: gravity, drag, lifetime, bounce, one-shot physical-material penetration
  and fuse. Impacts are reported as events so consumers apply damage and reuse `.fpsfx`/`.fpscue`/
  destruction.
- `WeaponComponent` (`.fpsobj` **v10**) gains `trigger-mode` (`semi`/`burst`/`auto`), `burst-count`,
  `rounds-per-minute`, `ammo-type` (`.fpsammo`), `projectile` (`.fpsprojectile`), `reload-cancel`,
  `tactical-reload-seconds`, `empty-reload-seconds`, `spread-base`, `spread-bloom-per-shot`,
  `spread-recovery`, `recoil-pitch` and `recoil-yaw`; `fire-mode` gains `projectile`. v9 files migrate
  unchanged and every new field defaults to the prior full-auto hitscan behavior.
- `Combat` now drives semi/burst/auto fire, RPM cadence, tactical/empty reload with optional tactical
  cancel, deterministic spread/recoil, and hands projectile rounds to an injectable spawn callback.
  Existing weapons and tests keep their previous cadence/reload/straight-shot behavior.
- Tests: `gameplay.weapons` (asset round-trip, v9→v10 migration, fire timing, reload state machine,
  recoil determinism, projectile ballistics/penetration/bounce/fuse, radial falloff and damage).
- **Pending human verification:** author an `.fpsammo`/`.fpsprojectile` in `fps_editor`, inspect the
  Details forms and Content validation, and review ADR 0064. No native GUI/visual check is claimed.
## Generic match rules, teams, respawn and match HUD (ADR 0065, 2026-10-16)

- `.fpsgamemode` v5: teams (repeated `team` records, friendly fire per team), kill score, match flow
  (warmup, rounds, round time limit, score limit, most-score or last-team-standing), respawn mode
  (individual or wave) and spawn protection. v1-v4 migrate in memory. Scene v22 adds a team tag to
  PlayerStart markers.
- `MatchFlow` (`engine/gameplay/match-flow.*`) runs WaitingToStart, Warmup, InProgress, RoundEnd and
  MatchEnd over `GameState`, emits OnMatchStateChanged / OnPlayerKilled / OnScoreChanged / wave events,
  and is driven by the sandbox Play loop.
- Shipped templates: `game-modes/deathmatch`, `team-deathmatch` and `elimination`
  (`.fpsgamemode`), with `ui/match-hud.fpsui` (round clock, scoreboard, kill feed).
- Part 2 (same ADR): editor Play runs the match flow, team spawns, HUD and bot damage through the
  shared `MatchPresenter`; the `.fpsgamemode` editor edits teams and respawn/match fields; Details
  sets PlayerStart spawn teams; `bot-slots` (v6) runs `BotSquad` bots that shoot the player with team
  friendly fire; `Player::applyDamage` and spawn protection block damage; legacy bot unchanged.
- Verification: Debug 57/57, Release 57/57, Release `--gpu-tests` 59/59. Tests in
  `tests/unit/match-rules-tests.cpp`, `gameplay-framework-tests.cpp` (templates) and `ui-tests.cpp`
  (match HUD structure).
- Play bot fix (rounds 1-2): squad bots are Mannequin characters (Idle/Walk) with a separate query-only
  hit capsule that follows them, ignore training dummies, fan out at shared spawns, show tracer/flash/
  sound when they fire, are hidden and unhittable while defeated and respawn per the Game Mode
  (delay or wave, team PlayerStart, spawn protection). Editor Play logs `subsystem=bot event=state`.
  Real-editor run (Release, deathmatch, autoplay): bots fired, hit and defeated the player. The
  starter bot Blueprint is now the Mannequin (format v8; starter scene bot scale 1). Visual check
  of looks, tracers and respawn still pending. Round 3: accuracy fixed (capsule hit-test sign error;
  aim error 6 degrees from the tuning table), editor HUD shows player health, Walk/Idle and yaw
  smoothing, shared `applyBotSquadFrame` with a long-run test, tracers/flash verified in an editor
  window capture (PrintWindow). Tests: `integration.starter-project`.
- Not done: bot-versus-bot combat, per-bot respawn inside a round, visual checks of the HUD and bot
  fights. See ADR 0065 for the full list and pending checks.

## Post Process Volumes and project anti-aliasing (ADR 0058, 2026-10-14)

- Generic `PostProcessVolumeComponent` supports Box/Unbound, enabled, priority, blend radius/weight,
  and per-field override bits for exposure, tonemapper, contrast, saturation and vignette. Bloom,
  depth of field, motion blur and LUT override bits are reserved only. `.fpsobj` v9 and scene v21
  serialize the component with adjacent in-memory migrations.
- Runtime resolution is camera-relative: Unbound first, then Box volumes by ascending priority and
  stable actor ID. Numeric fields blend by effective weight; non-overridden values fall through;
  tonemapper selection switches at 50% weight. Disabled volumes are ignored.
- Legacy `world-post` becomes one Unbound volume per migrated level. The obsolete World Settings UI
  and writer are removed. A temporary `legacy-aa-migration` record preserves the old FXAA bit until
  the migrated Project Settings document is explicitly saved.
- `project.fpssettings` v3 adds Rendering > Anti-Aliasing Method (`none` / `fxaa`). `sg.AntiAliasingQuality`
  still gates the composite FXAA filter; TAA and TSR are reserved and unavailable.
- Editor: Create > Volume > Post Process Volume, distinct icon, selected Box wire bounds, scale-gizmo
  resizing, Details override checkboxes and Map Check warning for equal-priority enabled Unbound
  volumes. Asset-editor native-window behavior is unchanged.
- Added scene/Blueprint/project-settings migration tests, editor icon/bounds checks and focused volume
  resolver tests for ordering, overrides, disabled state, blending and boundaries. Verification:
  `scripts/build.cmd windows-debug` **56/56**, `scripts/build.cmd windows-release` **56/56**, and
  `scripts/build.cmd windows-release --gpu-tests` **58/58**. clang-format **20.1.8**,
  `python scripts/check-format.py` and `git diff --check` pass.
- **Pending native verification:** create a volume in `fps_editor`; inspect icon, bounds and scale
  resizing; toggle each override; move the camera through the blend radius; check equal-priority
  Unbound Map Check output; change Project Settings > Rendering > Anti-Aliasing Method and the
  `sg.AntiAliasingQuality` group.

## Editor discoverability + AA migration + popup focus (2026-10-14)

- Settings > Project Settings… opens the project's existing `assets/project.fpssettings` through the
  generic asset editor using the shared requested-edit path (no duplicate file); a missing asset
  routes to Content with a Create > Project Settings hint. Content Details also exposes an
  **Edit Project Settings** button; Create > Project Settings is unchanged.
- Project open applies Project Settings to the newly loaded scene, so a pre-v21 level's legacy AA
  flag seeds the migrated method (`effectiveProjectAntiAliasingMethod`, unit-tested in
  `gameplay.content-assets`). Saving Project Settings applies the renderer method immediately and
  persists as v3.
- Tools > Behavior Tree Debugger (Starter Bot) opens the running bot's tree; the runtime debug state
  now records its source asset path (`BehaviorTreeRunner` / `gameplay::Bot`), the panel prints the
  live bot entity and actual tree path, and active-node highlights are suppressed when the open tree
  does not match the running tree (`behaviorTreeDebugMatchesAsset`, tested in `editor.ai`).
- Combo popups opened from a separate editor window are flagged `NoFocusOnAppearing |
  NoFocusOnClick`; the viewport backend maps that to a non-focusable OS window
  (`Window::setWindowFocusable`), fixing the window focus flicker while hovering dropdowns.
- Tests run: `editor.architecture`, `editor.ai`, `gameplay.ai`, `gameplay.content-assets` and the
  full Debug/Release/GPU gates; clang-format, format check and `git diff --check`.
  **Pending native verification:** click through the new menu items and dropdowns in `fps_editor`.

## Editor icons, viewport navigation and orthographic view (ADR 0062, 2026-10-11)

After the owner reverted the Studio redesign (ADR 0061), the old editor look stays and three pieces
return: the Lucide icon subset (ISC; toolbar, rail, Outliner type icons, Content file-type icons),
the viewport navigation overlay (view label and selection path, XYZ gizmo with click-to-snap, flip
and drag-orbit, Zoom/Pan/Camera/Projection buttons, numpad views) and a real orthographic projection
in `core::Camera`, the renderer (cascades, clustered lights, sky, specular view vector) and editor
picking/gizmos. Outliner eye/lock toggles were not restored. Debug CTest 56/56 (including new
`editor.viewport-nav`, camera, cascade and light ortho checks), Release CTest and Release
`--gpu-tests` (new ortho readback: shadow and depth/size test) pass; format and `git diff --check`
pass. **Pending human verification:** the interactive gizmo/buttons in `fps_editor.exe` (clicks,
drags, Camera button with a Player Start); screenshots were taken with `FPS_ENGINE_TEST_VIEW`.

## Roadmap status — 2026-10-10

- **Multi-viewport asset editor windows (ADR 0060):** Blueprint editor, UI Designer and the gameplay
  asset/data table/tag editors open as genuine OS windows by default (ImGui docking branch,
  engine-owned platform and renderer viewport backends, UI-only secondary swapchains). Host modes
  and per-asset window rectangles persist. Format, Debug/Release CTest, Release `--gpu-tests`
  (secondary swapchain create/present/resize/destroy under validation) and `git diff --check`
  pass. **Pending human verification:** move an editor window to another monitor, Alt+Tab to it,
  minimize it, dock two editor tabs, close a dirty editor window.

- **Issue #15 — genre-agnostic gameplay framework (ADR 0057, 2026-10-10):** steps 1–5 implemented.
  Generic systems stay in engine modules (ADR 0056); `CharacterMovement`, Pawn/Character components,
  Controller possession, GameMode spawning/respawn, GameState/PlayerState, PlayerStart, and four
  Camera Manager modes are now real runtime consumers. `.fpsgamemode`/`.fpsmove` v1 assets, `.fpsobj`
  v8, Scene v20 and `project.fpssettings` v2 are versioned with in-memory migrations. FPS now uses
  the shared movement component and a Pawn Blueprint containing its mannequin, camera, movement and
  hitscan WeaponComponent data. The Third-Person GameMode/Pawn and
  `scenes/third-person-test.fps` use the same mannequin, shared walk/jump, spring-arm camera and no
  combat component. The editor exposes GameMode/movement asset forms, Pawn components, World Settings
  override and a PlayerStart Create menu/icon. Generic gameplay script natives are available through
  `GameplayScriptContext`. Debug CTest **50/50**, Release CTest **50/50**, and Release
  `--gpu-tests` **52/52** pass. `clang-format 20.1.8`, `python scripts/check-format.py`,
  `git diff --check`, and Release asset validation (**239 assets, 0 issues**) pass.

  **Pending human verification:** open `build\windows-release\fps_editor.exe`, open the starter
  project, Play and verify movement/look/fire/reload, Stop and scene preservation; open
  `projects/fps-sandbox/scenes/third-person-test.fps` in the editor, verify the Third-Person mode
  spawns at its PlayerStart, the mannequin animates and moves, the spring arm retracts against cover,
  and Stop preserves the authored level. No GUI/visual verification has been performed.

- **Generic AI — behavior trees, blackboards and AI perception (ADR 0059, 2026-10-11, issue #78):**
  the AI core (blackboards, behavior trees, perception, `AIController` runner, shipped
  `assets/ai/bot.fpsbb` + `ai/bot-combat.fpsbt`) is complete. This slice finished the consumer and
  tooling: `gameplay::Bot` now loads those assets, injects its `BotConfig` tuning, and runs them
  through the `BehaviorTreeRunner` + `PerceptionComponent` every simulation tick (the M4.7 hard-coded
  state machine is removed; only physics movement, navigation, hitscan `Combat` fire and aim error
  remain FPS-specific). The editor gained Behavior Tree and Blackboard ImGui panels
  (`projects/fps-editor/ai-editor-ui.hpp`, built on `ai-editor.hpp`) with a node tree,
  add/remove/reorder, decorators/services, per-node Details, Content Drawer create/open, and a
  Play-time live debugger that highlights the active branch and shows the selected AI's blackboard
  values. Gameplay script nodes now expose typed blackboard access for every key kind
  (`SetBlackboardBool`/`GetBlackboardBool` plus `Int`, `Float`, `Vector`, `Entity`, `Name`). The
  existing M4.7 bot regression (line-of-sight, navigation route, walk-stop, reaction, aim error)
  passes against the data-driven bot. Debug CTest **52/52**, Release CTest **52/52**, and Release
  `--gpu-tests` **54/54** pass. **Pending human
  verification:** open the Behavior Tree/Blackboard editors in `fps_editor`, author a small tree,
  Play and confirm the live debugger highlights the active branch and shows the bot's blackboard
  values; review ADR 0059 and the `.fpsbb`/`.fpsbt` formats. No GUI/visual check has been performed.

> **New agent? Read `docs/agent/HANDOFF.md` first** — current state, gates, in-flight branch and
> known issues for the showcase work (ADRs 0036–0047).

- **Runtime UI framework, widget graphs and the UI Designer (ADR 0055, 2026-10-10, issues #75/#76):**
  `.fpsui` Widget Blueprints (14 widget types, versioned text, round-trip + rejection tests) with
  measure/arrange layout and DPI scaling, hit testing, hover/press/focus, keyboard + gamepad
  navigation, input modes, bindings and `{Variable}` text, and events routed into `.fpsgraph`
  (graph **v2**: call arguments, result variables, event payloads; v1 migrates). Script nodes:
  Create Widget, Add to Viewport, Remove from Parent, Set Visibility/Text/..., Set Input Mode, Show
  Mouse Cursor, Set Game Paused, Get/Set Scalability Level, Get/Set Video Setting, Apply/Save
  Video Settings, Quit Game, Open Level. Inter (OFL) drawn through stb_truetype into an atlas; the
  renderer got an isolated game UI layer (`setGameUiTexture`/`drawGameUi`) and `Window` the pixel
  size/pointer. Pause is data: `input-actions.fpsinput` binds `pause` to Esc/P/Start and a `ui`
  context, `ui/game-mode.fpsgraph` (project setting `game-mode-graph`) creates the HUD and toggles
  `ui/pause-menu.fpsui`, which reproduces the old Esc menu (preset, eight groups, screen %, max
  FPS, VSync, window mode, FOV, Resume, Quit); the HUD (`ui/hud.fpsui`) is a widget bound to
  gameplay globals. The hardcoded sandbox menu, `VideoMenu` and the HUD menu fields are removed;
  the pixel HUD stays as the fallback. Editor: Create > User Interface > Widget Blueprint and a UI
  Designer (palette drag-in, hierarchy reorder/reparent, canvas preview at selectable resolutions
  with move/resize handles and anchor presets, Details with Alt+click reset and multi-edit, Graph
  tab) whose edits share the editor-wide undo timeline; editor Play runs the same GameUi. Docs:
  `docs/architecture/ui.md`. Checked in screenshots (sandbox pause menu and HUD, editor Play pause
  menu, Designer); mouse selection in the sandbox menu works, arrow keys could not be driven by
  SendKeys (numpad scancodes) and are covered by unit tests. Not done: scroll box/grid/text
  input, Open Level beyond restarting the sandbox level, dragging on the canvas between
  non-canvas parents.
- **Character and Weapon assets (ADR 0052, 2026-10-10, issue #94):** the last hardcoded content in
  C++ is data. `.fpschar` (body mesh/texture, clip names + blend speeds, IK joint names, first-person
  hidden joints, eye/body offsets, elbow hints, third-person settings) and `.fpsweapon` (mesh,
  texture, size, grip/handguard/magazine/muzzle/ejection sockets, hold pose, hands, sway, walk bob,
  landing, sprint pose, recoil spring and camera kick ranges, reload keyframes) are versioned text
  assets with round-trip and rejection tests; `project.fpssettings` `default-character` /
  `default-weapon` choose them (empty = engine defaults equal to the shipped
  `assets/characters/mannequin.fpschar` / `assets/weapons/m4.fpsweapon`). A scenario replay
  recorded from the old hardcoded code pins the look (within 3 mm; the reload tilt is a spline
  through keyframes instead of a sine). Shell casings now spawn at the ejection socket. Editor:
  Create > Character / Weapon, Details-style forms with Alt+click reset to default, keyframe list,
  Project Settings pickers; edits apply on the next Play. Native visual check of Play and of the
  forms is pending.
- **PBR materials + IBL, slice 6 - milestone 1 complete (ADR 0054, 2026-10-10):** Material asset
  editor (Create > Material, Details-style form, instances resolved on open and saved as
  overrides), live viewport preview of unsaved edits (`Renderer::setMaterialPreview`), material
  sets rebuild on value-only changes. Tests: editor material create/instance round trip, GPU
  preview emissive change.
- **PBR materials + IBL, slice 5 (ADR 0054, 2026-10-10):** image-based reflections: the sky
  gradient (or the Sky Light's source) is GGX-prefiltered on the CPU into an RGBA16F cube and
  sampled by roughness, with a precomputed split-sum BRDF table replacing the analytic fit;
  `sg.ReflectionQuality` High/Epic/Cinematic = 64/128/256 capture. Tests `renderer.ibl`.
  Screenshots `screenshots/pbr-slice5-ibl-default.png`, `pbr-slice5-ibl-metal-walls.png`
  (build-copy wall Blueprint set to polished metal, not committed).
- **PBR materials + IBL, slice 4 (ADR 0054, 2026-10-10):** normal mapping (cotangent frame from
  derivatives for mesh UVs, whiteout triplanar for world-grid surfaces; flat-normal fallback);
  glTF importer reads the full metallic-roughness material (normal, ORM, emissive, factors,
  alpha mode, double-sided) and the editor drop writes `imports/material-<hash>.fpsmat`; Poly
  Haven props get their `nor_gl` + ARM maps via `materials/polyhaven/*.fpsmat`. Screenshot
  `screenshots/pbr-slice4-normal-maps.png`.
- **PBR materials + IBL, slice 3b (ADR 0054, 2026-10-10):** scene v19 per-actor `material`
  record and `.fpsobj` v7 mesh `material` field (v18 / v6 migrate to the engine default);
  Details > Material picker for plain actors; renderer resolves project `.fpsmat` chains with hot
  reload; samples `polished-metal`, `glossy-plastic`, `glow-panel`. Demo screenshot (build-copy
  Blueprints edited, not committed): `screenshots/pbr-slice3b-materials-demo.png`.
- **PBR materials + IBL, slice 3a (ADR 0054, 2026-10-10):** GGX / height-correlated Smith /
  Schlick shading for sun, extra suns and clustered lights, split-sum ambient specular; per-surface
  material descriptor set (base colour, ORM, emissive, opacity + `Material` uniform) with sRGB
  colour / linear data uploads and white fallbacks; the engine default surface is
  `assets/default.fpsmat` (packaged). Hardcoded roughness 0.72 / metallic 0 removed from C++.
  Screenshot `screenshots/pbr-slice3a-ggx-after.png` (matches slice 2 for the default surface);
  Release sandbox scene GPU ~2.3 ms at 2560x1440.
- **PBR materials + IBL, slice 2/6 (ADR 0054, 2026-10-10):** checker and imported textures upload
  with full mip chains (GPU linear blits) and sample through repeating trilinear samplers with
  anisotropy from `sg.TextureQuality` (Low 1, Medium 4, High 8, Epic/Cinematic 16, clamped to the
  GPU). Replaces nearest, single-level sampling. Screenshot `screenshots/pbr-slice2-mips-after.png`;
  Release sandbox ~254 FPS at 2560x1440 (no before run on this machine state).
- **PBR materials + IBL, slice 1/6 (ADR 0054, 2026-10-10):** `.fpsmat` v1 render material /
  material instance format (parent chain, overrides only, cycle + 8-level depth limit), shipped
  `materials/default.fpsmat` (roughness 0.72, metallic 0), `core.material-asset` tests. The
  renderer does not consume it yet (slices 2-6).
- **Cascaded sun shadows, engine scalability and video settings (ADR 0053, 2026-10-10):** the
  primary Directional Light gets 1-4 texel-snapped cascades (Dynamic Shadow Distance, Num Cascades,
  Cascade Distribution Exponent, Cascade Transition Fraction on the component; scene v18, `.fpsobj`
  v6, older files migrate) with blended transitions, 10 % slack reuse and a static/dynamic caster
  cache. Unreal-style Engine Scalability: Low/Medium/High/Epic/Cinematic = eight `sg.*Quality`
  groups (View Distance, Anti-Aliasing, Post Processing, Shadows, Reflections, Effects, Textures,
  Global Illumination; High = project baseline) that change real cost: cascades/map size/distance/
  PCF/local shadow budget, far plane + scenery culling, FXAA and grading, sky reflections, FX pool
  scale, texture size cap, flat vs hemispheric ambient. `user.fpsvideo` stores the preset and
  groups, `r.ScreenPercentage` (scene target scale), `t.MaxFPS`, `r.VSync`, window mode and FOV
  (editor: Settings menu, viewport Scalability dropdown, Video Settings panel, console variables;
  sandbox: Esc menu). GPU timestamp pass timings in the profiler. Release editor Play, RTX 5070:
  299-304 fps / 0.17 ms GPU shadow (Low) vs 291-296 fps / 0.86 ms (High) vs 280-283 / 0.97 ms
  (Cinematic); single-map baseline 237-251 fps. Gates: Debug 46/46, Release 46/46, GPU 48/48.
  Sandbox menu and editor panel checked in screenshots; the native Settings menu items and true
  fullscreen are untested by hand.
- **Lights, Sound Emitters and viewport icons (ADR 0050, 2026-10-09):** LightComponent
  (Directional/Point/Spot) in Blueprints (`.fpsobj` v4) and on scene actors (scene v16, also an
  `audio` record for Sound Emitter actors; v15 migrates); a Directional Light actor drives the sun;
  up to 64 forward-shaded local lights per frame (importance selection, inverse-square + window,
  spot cones); `.fpsfx` v2 transient lights on the muzzle flash and explosion. Editor: icons for
  mesh-less actors (click/multi-select/gizmo, View > Show Icons), radius/cone/arrow helpers,
  Create > Light / Audio, Details sections with Alt+click reset and multi-edit, Blueprint Add
  Light. Starter arena: ruin lamps + target spotlight (68 entities). Native editor visual check
  pending. Its local-light shadow, clustering, sky light, icon-depth and directional limitations
  are resolved by ADR 0051 below.
- **Local light shadows, clustered lighting, Sky Light, multiple directional lights and depth-aware
  icons (ADR 0051, 2026-10-09):** Point/Spot `castShadows` + `shadowBias`/`shadowSlopeBias`
  (Spot = one perspective map, Point = 6 cube faces in a depth array, 3x3 PCF, texel-scaled
  bias/normal offset, per-layer caster culling and a changed-only cache); project settings
  `max-shadowed-lights` (8), `shadow-resolution` (512) and `shadow-layers` (24) pick the most
  important shadowed lights, the rest fall back to unshadowed (stats + Map Check). Clustered
  forward lighting: 16x9x24 exponential froxels, CPU assignment, per-cluster loop, 256 visible
  lights, std430 light/cluster buffers. `LightType::Sky` (Create > Light > Sky Light, dome icon,
  captured-scene or specified colour, lower hemisphere colour) replaces the World Settings ambient
  while present. Up to 4 directional lights light the scene, one primary sun (`atmosphereSun`,
  default first) owns the sun shadow; warnings in Details, the Output Log and Build > Map Check.
  Viewport icons are CPU ray-tested against mesh actor boxes: occluded icons fade and are not
  clickable. Scene v17, `.fpsobj` v5 (older versions migrate), ADR 0050 limitations removed.
  Gates: Debug 44/44, Release 44/44 and GPU 46/46. Release editor Play profile (starter
  arena, noisy machine): 170 fps / 2.9 ms render before; 150-225 fps / 1.7-3.2 ms after. Native check of
  the new Details/Map Check UI is pending; shadows were checked in a Release editor screenshot.
- **Blueprint instance Collider overrides (ADR 0049, 2026-10-09):** level Details edits an
  instance's inherited Collider per field (override color + reset arrow, Reset all, multi-edit);
  scene v15 `collider-overrides` record (v14 migrates); resolver/cache apply and invalidate;
  "Edit Blueprint" opens the Blueprint at the component; Blueprint editor shows "Stop Play to edit"
  during Play. Native visual check pending.
- **M0–M3: COMPLETE.** M3 includes the professional editor UI pass; its independent Debug/Release,
  CTest, native GUI, formatting, and diff results are in `validation-editor-ui-visual.md`.
- **M4 — Content & Gameplay Foundation:** M4.1–M4.7 and M4-VS1 are implemented; M4.8 packaged
  sandbox is next. Native M4 acceptance checks remain tracked separately.
- **Most recent completed work:** R6 issue #38, Audio mixer, streaming & compressed formats first
  slice. **Active user-authorized branch slice:** showcase/level, the starter-scene refresh and
  world-space grid mapping (ADR 0044), building on the lighting/image-quality foundation (ADR 0043);
  M5 remains deferred.
- **Starter arena CC0 prop pass:** crates, barrels, concrete cover and physics props now use Poly
  Haven 1k glTF models with their own base-colour JPEGs (`third-party/polyhaven/`, CC0, ~6.9 MB).
  Root cause of the black crates: since ADR 0044 imported meshes sample their authored UVs, and the
  crate Blueprints paired Kenney palette-UV models with the dark prototype grid, so every face read
  a ~3% linear-luminance patch. Targets now use the Kenney `colormap.png`. The third-party asset
  test imports each new model (metre scale, UVs) and fails any Blueprint whose sampled albedo is
  near-black. Starter scene has 58 entities; navigation was rebaked.
- **R3 issue #18 — Visual scripting runtime integration:** ADR 0030 and ADR 0035 are Proposed - needs
  human review. `ScriptComponent { graphResource }` is reflected and serialized as an additive v1
  `.fpsobj` record; old records still load. ResourceManager assigns `.fpsgraph` stable identity,
  caches snapshots, reports load failures and Blueprint graph dependencies. Shared
  `GameplayGraphRuntime` is used by sandbox and editor Play, with transient per-entity VM instances,
  `OnBegin`, fixed 60 Hz `OnTick(delta)`, and Combat-targeted `OnHit(damage)`. Graph diagnostics and logs
  reach engine logs/editor status. The training target Blueprint now assigns the former log graph.
  Blueprint Inspector adds/removes ScriptComponent and provides a project graph picker with compile
  errors inline; Content recognizes graph types and validates compilation. Focused tests cover
  component round-trip, legacy load, invalid/missing graph diagnostics, lifecycle dispatch, entity hit
  routing and starter target behavior. Debug `scripts\build.cmd windows-debug` and Release
  `scripts\build.cmd windows-release` passed with CTest **31/31** each. clang-format **20.1.8**,
  `python scripts/check-format.py`, and `git diff --check` passed. No dependency or license changes.

  Remaining issue #18 work includes graph editor/debugger, broader data-flow and payload support,
  graph-authored functions/macros/interfaces/inheritance, active hot reload and native code generation.
  **Pending human verification:** open the starter project in `fps_editor`, inspect the Training Target
  Blueprint's Script component and graph compile state; Play, fire at a target, confirm the script log;
  Stop and confirm authored scene state is unchanged. Also launch the sandbox, press Space, hit a target,
  and confirm the same log. No manual GUI/visual check was performed.
- **R7 issue #42 — Production physics layer (first vertical slice):** implementation and focused
  tests are recorded below; ADR 0027 is Proposed - needs human review. Character-mover replacement,
  async physics, profiling, authored joints/editor viewer, ragdoll, destruction and vehicles remain
  deferred. No native visual/manual physics viewer check was performed.
- **R6 issue #38 — Audio mixer, streaming & compressed formats:** the mixer/attenuation first slice is
  implemented below; ADR 0026 is Proposed - needs human review. Streaming/compressed formats remain
  design-only and audible verification is pending.
- **Roadmap issue #17 — Gameplay tags and data tables:** first vertical slice implemented below;
  ADR 0025 is Proposed - needs human review. The typed BotTuning table is consumed by StarterBot;
  native Content visual verification remains pending.
- **R2 issue #11 — Production Content Browser (first vertical slice):** search/filtering, versioned
  user collections/tags, transactional asset move/reference fix-up, registry reference display and
  command-palette actions are implemented below; ADR 0029 is Proposed - needs human review. Native
  GUI verification is pending. Renderer thumbnails/previews, bulk/folder operations, redirectors,
  watching and drag/drop improvements remain deferred.
- **M5 — AI-Native Development System: AFTER M4; not started.** It will use the engine content and
  gameplay primitives established by M4. M6–M8 remain in specification order.

## Showcase/physics - Data-driven materials, effects and BF-style destruction (2026-10-08, ADR 0048)

- Physical Material, Effect, Sound Cue, Destruction Preset and Project Settings assets replace the hardcoded
  surfaces, weapon effects, weapon audio and destruction presets. Scene v14 / .fpsobj v3 with migrations.
- Destruction: damage types, stages, local cell holes, structural collapse, explosive chain reactions, debris budget.
- Pending human verification: Play the sandbox, breach the south ruin and shoot the explosive barrels.

## Showcase/physics — Destructible objects (2026-10-08, ADR 0047)

- `DestructibleComponent` has Glass/Wood/Concrete/Metal/Custom presets plus health, fragments,
  impulse threshold, debris lifetime/fade/collision, mass scale, break impulse, spread,
  splinter and fractures. It is stored on Blueprints (`.fpsobj` v2, written only when present)
  and as a per-actor override (scene v13). v12 scenes and v1 Blueprints migrate.
- `gameplay::Destruction`, ticked by `Player` in the sandbox and editor Play, takes shot
  damage, radial damage and contact impulses. A break replaces the body with up to 64
  deterministic plane-sliced box fragments: Dynamic physics bodies that inherit texture and
  tint and fly outward. Each break adds a material particle burst and a CC0 break sound. Metal
  dents instead of breaking. Live fragments are capped at 256 (oldest evicted), and debris
  shrinks away and its bodies are destroyed. `physics::World` gained runtime
  `addBody`/`removeBody`, `bodyTransform`, a non-blocking debris layer and contact impact
  reporting.
- Editor Details has a Destructible section (preset dropdown, every field editable,
  multi-select mixed values, Blueprint inherit/override). The Blueprint inspector has
  Add/Edit Destructible.
- Starter arena: the crates and physics crates are Wood, the low barriers Concrete, and three
  new glass panes stand in the west lane (scene now has 61 entities; nav rebaked).
  `CenterCoverCrate` has a disabled override and the centre cover is unchanged.
- Tests: `gameplay.destruction`. Limits: box fragments (no mesh slicing), the bot world and
  nav ignore breaks, F restart keeps breaks (Return/Stop restore).
  **Pending human verification:** in the sandbox and editor Play, shoot the glass panes, a
  crate and a barrier, and knock a physics crate into glass. Check the shard, plank and chunk
  look, the dust, the sounds and the fade. Then Stop/Return and confirm everything is
  restored. In the editor, check the Details preset dropdown and multi-select editing.

## Showcase/weapon — Hitscan weapon feedback (2026-10-08, ADR 0046)

- `WeaponFeedback` (sandbox and editor Play) adds travelling tracers, a 50 ms muzzle flash,
  impact particles that depend on the surface (sparks, wood chips, concrete grit/dust) and
  64 persistent bullet holes on static geometry. It also adds camera shake with an FOV punch and
  extends the hit marker. Emissive works through tint alpha > 1.5 in `scene.frag`;
  `renderer.cpp` is unchanged. Pools are bounded with stable ids, and a warm pool makes no
  per-frame allocation.
- Shots push Dynamic bodies through `World::applyImpulse` with mass-scaled impulses.
  `RayHit::normal` and the richer `CombatEvents::Shot` and `dryFire` fields are new.
- CC0 weapon audio (`third-party/weapon-audio/`, LICENSES.md) covers shot, reload (mag out, mag
  in, bolt), dry fire, impacts by surface and shell casings. Gain and pitch vary per play. The
  mixer gained `PlaybackOptions::pitch` and linear interpolation.
- `gameplay.weapon-feedback` covers lifecycle, caps, classification, impulses and pitch.
  **Pending human verification:** fire in the sandbox and in editor Play. Check that tracers
  read, flashes look right, holes stay on walls, crates and barrels get knocked, and sounds
  are right per surface.

## Showcase/weapon — Player character and rifle (2026-10-08, ADR 0045)

- Editor Play and the sandbox show the CC0 mannequin in true first person (head hidden) holding the
  Kenney blaster-k rifle lower right; locomotion/jump/aim/fire/reload animation, recoil, sway,
  muzzle flash, tracers and impact sparks; HUD ammo readout unchanged (`30/90`).
- Importer accepts the real assets (smooth normals, sliver triangles dropped, 1M key budget).
- Tests: `gameplay.character-presentation` (blend weights, actions, aim math, ammo text, real
  mannequin pose: hidden head, rifle placement, effects lifecycle, recoil recovery, reload pose),
  `resources.third-party-assets`.
- Verified by sandbox screenshots (idle first person). Pending human verification: firing feel
  (flash/tracer/impact visibility), reload animation timing, editor Play visuals, walking bob.

## Showcase/lighting — Lighting and image-quality slice (2026-10-08)

ADR 0043 is **Proposed - needs human review**. Scene format v12 persists optional `world-light`
settings (directional sun, warm RGB/intensity, shadow toggle, sky/ground ambient, and horizon/zenith
gradient); v1-v11 scenes migrate in memory to the pleasant raised-sun defaults. `world-post` gains an
optional FXAA toggle, default on. World Settings exposes Lighting controls through the existing
drag/vector helpers and continues to use the scene snapshot/undo transaction path.

The renderer now records a 2048² directional depth pass in the frame graph, fitted to scene mesh
bounds with texel-snapped light-space projection. Static and CPU-skinned meshes cast; Lambert plus
roughness-controlled Blinn-Phong shading receives 5x5 PCF shadows with raster slope bias and a
1.5-texel normal offset. The follow-up lowered sky/ground ambient, set default post contrast to 1.08
(exposure remains 1.0), and retained a 45-degree sun; the HDR scene pass draws the camera-oriented
sky gradient. Shadow visibility attenuates only direct sun/specular light; the reduced, blue-tinted
hemispheric fill remains unshadowed. Composite processing uses ACES and FXAA with exactly one sRGB
transfer. `RendererStats`
reports shadow draw count and CPU command-recording milliseconds. Packager validation requires the
full 11-stage scene, shadow, sky, overlay, UI, and composite SPIR-V set.

Focused tests cover scene v11 migration/v12 lighting and FXAA round-trip, invalid light records,
shadow bounds/texel snapping, frame-graph depth-read transitions, both FXAA modes, packaged shader
presence, and a GPU readback assertion that a cube's floor shadow is darker than an unshadowed floor
pixel. Final verification: Debug `scripts\build.cmd windows-debug` CTest **38/38** and
`scripts\build.cmd windows-debug --gpu-tests` **40/40**; Release equivalents **38/38** and **40/40**.
Strict GPU suites ran with Vulkan validation and synchronization validation. `clang-format` 20.1.8,
`python scripts/check-format.py`, and `git diff --check` pass.

The existing `renderer-visual-test.ps1` captured and visually inspected the starter arena before and
after at `docs/agent/screenshots/starter-before.png` and `docs/agent/screenshots/starter-after.png`.
The final after capture shows center target RGB **223,131,123** (baseline **191,98,98**) and passed its
scene/texture/sky/shutdown assertions. No assets or dependencies were added.

**Pending human verification:** in `fps_editor`, edit/reset sun direction, intensity, ambient and sky
colors; toggle Cast Shadows/FXAA; save/reload; exercise undo/redo and Play/Stop preservation. Visually
inspect the editor viewport and a moving or animated caster, and review the single-map quality and
performance trade-off in ADR 0043. The GPU test is not a substitute for that GUI/art review.

## Showcase/level — starter scene refresh (2026-10-08)

ADR 0044 is **Proposed - needs human review**. The project startup scene is now authored as current
scene v12 and keeps the existing player spawn and training-target ids. The checker arena is replaced by
a light-grey grid floor, low boundaries, darker cover and tall blocks, orange target accents, a raised
platform with ramp/stairs, Kenney crate/target GLBs, and four Dynamic practice cubes with explicit mass
and restitution. The training-target Blueprint retains its `OnHit` ScriptComponent. Static source GLBs
are referenced and loaded through ResourceManager. A world-space normal-weighted triplanar scene shader
maps the selected Kenney grid textures at a scale intended to keep cells near one meter regardless of
box scale. Every visible starter actor has an explicit project texture; the bot and animated banner no
longer inherit the fallback checker. The editor starts from an elevated three-quarter overview; the
starter scene sun uses a lower angle for longer directional shadows. The sandbox retains its baked
navigation debug overlay at reduced opacity to keep the grid and gameplay props legible while bots
continue using the same path data.

The source project has a freshly baked `assets/navigation/scenes/starter_arena.fpsnav`. The expanded
`integration.starter-project` checks the grounded `(0, 0, 3)` spawn, explicit project materials, three
retained target IDs and ScriptComponent hit dispatch, direct ResourceManager loading of Kenney GLBs, four Dynamic cubes with
mass/restitution and simulated movement, scene save/reload, bot navigation/engagement and obstacle
occlusion. Debug CTest passed **39/39**; Release passed **39/39**; strict Release `--gpu-tests` passed
**41/41**. `renderer-visual-test.ps1` verified the project grid/target uploads, grey floor, orange target
samples and clean renderer shutdown. `editor-visual-test.ps1 -ExerciseShowcase` opened the project,
captured Edit, verified editor Play/Stop preserved the authored scene, and captured sandbox Play.
clang-format **20.1.8**, `python scripts/check-format.py` and `git diff --check` pass.

Inspected captures: `docs/agent/screenshots/level-editor.png`,
`docs/agent/screenshots/level-sandbox-play.png`, and `docs/agent/screenshots/level-renderer-polished.png`.
**Pending human verification:** review ADR 0044; in `fps_editor`, inspect the default framing and
lighting controls, test undo/redo and Play/Stop manually. In the sandbox, walk/jump around the raised
platform via both stair and ramp paths, bounce/interact with the physics cubes, and shoot/reload against
each target. Review one-meter grid readability and the triplanar/nav-overlay cost on target Windows/
Vulkan hardware. The visual harness does not substitute for this playability/art review.

## R5 issue #32 — Animation graph runtime integration

ADR 0028 and ADR 0035 are **Proposed - needs human review**. The existing graph API now attaches through
optional `AnimationComponent.graphResource`; the existing clip/speed/loop path remains selected when
the graph path is empty. ResourceManager provides `.fpanim` identity/source snapshots and Blueprint
dependency tracking. Graph assignment is resolved against the same skeletal Mesh, then `AnimationSystem`
owns GraphPlayer or clip playback and feeds graph poses into CPU deformation. Editor Play and sandbox
both select that runtime path. Blueprint Inspector lists available `.fpanim` files and reports
mesh-specific validation inline; inherited instance view is read-only. Content recognizes and
validates graph resources. Existing `.fps`, `.fpsobj`, `.fpsmesh`, `.fpsproj` and clip-only assets remain
compatible. No dependency or license changes.

Focused tests cover a ResourceManager-resolved `AnimationComponent` `.fpanim` assignment, typed
parameter-driven state change and deformed output, alongside existing graph pose/state/notify/root-motion
checks. The integration suite also exercises the project-backed ScriptComponent target behavior. Debug and Release builds +
CTest **31/31** passed in each configuration. clang-format **20.1.8**,
`python scripts/check-format.py`, and `git diff --check` passed. No dependency or license changes.

Limits: parameters start at authored defaults; no editor parameter panel, gameplay-to-animation
parameter binding, montage/curve/sync-group/Anim LOD/profiling, graph authoring UI, IK, retargeting,
compression or GPU skinning. **Pending human verification:** open the starter project in `fps_editor`,
assign a valid `.fpanim` to a skeletal Blueprint and Play; verify state/pose change and Stop preserves
authored data. Repeat in the sandbox. The starter project currently has no authored `.fpanim` consumer,
so a small test graph asset must be created or copied into project assets for this manual check. No
visual/GPU/manual GUI check was performed.

## R7 issue #42 — Production physics layer (first vertical slice)

ADR 0027 is **Proposed - needs human review**. `physics::World` now provides engine-owned raycast,
sphere/capsule sweep and sphere overlap APIs with two-sided 32-bit layer/mask matching, query-enabled
filtering and ignored scene entity ids. Results retain target/entity identity and report surface id,
friction and restitution. Combat and Bot call the descriptor-based raycast with the compatibility
defaults; the previous `World::raycast` overload remains available.

`ColliderComponent` exposes reflected friction, restitution, surface id, single-bit layer and mask.
The version-1 `.fpsobj` fields are appended, legacy collider records default to friction 0.2,
restitution 0, surface 0, layer 1 and all-layer mask. Blueprint resolution carries those values to the
runtime physics body; Jolt receives the material coefficients. `.fps`, `.fpsmesh`, and `.fpsproj`
formats and dependency pins are unchanged. A runtime fixed-joint wrapper accepts stable entity ids;
`bodyPosition` provides copied state for tests. `exportDebugDraw` returns collider descriptors plus
box wire lines with no renderer dependency.

Focused tests cover query geometry, masks/ignore ids, failure validation, material metadata and
Blueprint reflection/round-trip/legacy loading, fixed-joint endpoint rejection and separation
stability, and debug export. Existing player/Combat/Bot and starter-project coverage remains green.
`docs/architecture/physics.md` documents units, axes, query semantics and boundaries.

Verification: `scripts\build.cmd windows-debug` and `scripts\build.cmd windows-release` passed with
CTest **25/25** in each configuration. clang-format **20.1.8**, `python scripts/check-format.py`, and
`git diff --check` passed. No dependency or license changes.

Limits: this is a runtime first slice, not the entire R7 issue. `CharacterVirtual` remains the player
mover; no async stepping/profiling, authored joint serialization/editor controls, renderer/editor
debug viewer, ragdoll, destruction or vehicles are included. **Pending human verification:** review
ADR 0027's layer/mask match rule, appended `.fpsobj` compatibility and runtime-only joint/debug
export decisions. No GUI, visual, GPU or audible physics check was performed.

## R6 issue #38 — Audio mixer, streaming & compressed formats (first vertical slice)

ADR 0026 is **Proposed - needs human review**. `AudioSystem` now mixes voices through built-in Master,
SFX and Ambient buses with independently validated gain. SFX/Ambient feed Master; playback options
select a route. At the 32-voice bound, a request steals the lowest-priority eligible Playing voice,
breaking ties by oldest play sequence and slot; paused voices are protected, and requests below all
active priorities fail with an actionable diagnostic. Handles remain generation-checked.

The deterministic synchronous offline renderer writes interleaved stereo float at 48 kHz to caller
storage, advances the active mixer cursors and clamps summed output to `[-1,1]`; it uses no device,
file IO or logging. The device callback reuses the same bounded mix routine and preserves try-lock,
silence-on-contention behavior. miniaudio types remain private. Blueprint emitters now store bus,
priority and rolloff selection alongside the existing min/max distances. `InverseDistance` preserves
the original default formula; `Linear` is selectable. Legacy version-1 `.fpsobj` emitter entries that
omit the added trailing fields load with Ambient/InverseDistance/priority-0 defaults. No serialized
format version, third-party dependency or license changed. The starter sandbox passes these values to
the audio runtime.

Focused `gameplay.audio` coverage checks headless bus gain/routing, deterministic offline output,
stereo span validation, attenuation curves, out-of-range priority, low-priority rejection, lowest
priority/oldest voice selection, paused voice protection, stale handles and clipping. `gameplay.game-objects`
checks new component field round-trip/validation and loading of the old v1 emitter layout. Debug and
Release `scripts\build.cmd windows-debug` / `scripts\build.cmd windows-release` passed with CTest
**25/25** in each configuration. clang-format **20.1.8**, `python scripts/check-format.py` and
`git diff --check` pass. No audible device check was performed.

Limits: fixed three-bus topology only; no arbitrary submix graph, DSP/effects, meters or audio editor.
Streaming and compressed formats are architecture-only; codec selection, licensing, buffer ownership,
seeking and decode failures need a later reviewed decision and implementation. Attenuation settings are
typed Blueprint properties, not standalone ResourceManager assets. **Pending human verification:**
review ADR 0026's bus topology, equal-priority stealing, Blueprint backward-compatibility and offline
render contract; launch `build\windows-release\fps_sandbox.exe`, press Space, fire the rifle and listen
for `rifle-shot.wav`, confirm the looping `signal-loop.wav` remains audible and changes with distance,
then press P to pause/resume and Q to stop the loop/return. This verifies audible behavior only; there
is no in-editor mixer control to audition per-bus gain changes yet.

## Roadmap issue #17 — Gameplay tags and data tables (first vertical slice)

ADR 0025 is **Proposed - needs human review**. `GameplayTagRegistry` loads version-1 project tag data
with deterministic nonzero 64-bit FNV-1a IDs, explicit parent validation, collision/duplicate checks,
and hierarchical matching. The starter project loads and validates its bot tag hierarchy at startup.
The Content validates selected `.fptags` files and reports tag count.

`ResourceKind::DataTable` adds stable `table://` identity, manager-backed load/reload/cache state and
diagnostics for bounded, versioned `.fpstable` sources. The first closed typed schema is `BotTuning`;
the starter `StarterBot` row supplies all existing `BotConfig` tuning values to the runtime Bot. The
old `bot.cfg` reader remains available for compatibility, while the starter runtime no longer reads
it. The Content displays table row values read-only. `.fps`, `.fpsobj`, `.fpsmesh`, and
`.fpsproj` formats remain unchanged; no dependency or license changes.

Focused `gameplay.tags-and-data-tables` coverage exercises deterministic IDs, parent matching,
invalid-version/missing-parent non-replacement, manager identity/loading, typed BotConfig adaptation,
unsupported versions/extensions, and duplicate row failures. `editor.assets` checks that the Content
Drawer validates and shows the read-only typed table row and tag-registry summary. The starter-project
integration now gets runtime bot tuning from the ResourceManager table. Debug and Release
`scripts\build.cmd windows-debug` / `scripts\build.cmd windows-release` passed with CTest **25/25**
in each configuration. clang-format **20.1.8**, `python scripts/check-format.py`, and
`git diff --check` pass.

Limits: tags are loaded as a startup registry rather than ResourceManager resources; there is no tag
manager/editor authoring UI. Only BotTuning tables are typed; generic schema registration, table
editing, data-asset inheritance, cooking and migrations are deferred. **Pending human verification:**
open `projects/fps-sandbox` in `fps_editor`, select and Validate `assets/bot-tuning.fpstable`, confirm
the StarterBot row/typed values display read-only, select and Validate `assets/gameplay-tags.fptags`,
confirm the tag count, then Play and verify the StarterBot still moves/engages from the table-driven
tuning. Review ADR 0025's stable hash/collision, explicit-parent, file-format and closed-schema choices.

## R2 issue #11 — Production Content Browser (first vertical slice)

ADR 0029 is **Proposed - needs human review**. The Content search matches asset filename,
relative path, kind, current validation state and editor-owned tags; kind and validation state are
selectable filters. Named collections and asset tags persist in version-1 `.fps-editor-content` at the
project root, outside runtime assets. Unknown versions fail without replacing the current in-memory
metadata. Collections can be created, assets added, and tags entered from Content Details.

`AssetRegistry::renameMove` refuses path escape, extension changes and overwrite, scans authored
`.fpsobj`, `.fps`, and `.fpstable` files for exact quoted project-asset paths, structurally validates
staged edits, then moves the asset and replaces reference documents with rollback backups. The editor
exposes the move from selected asset Details. "Show References" opens the selected asset's existing
ResourceManager referencer details, and search/show-reference/rename-move are command-palette entries.
No `.fps`, `.fpsobj`, `.fpsmesh`, `.fpstable`, or `.fpsproj` format changed; no dependency or renderer
changes. The registry graph remains authoritative for represented resource dependencies; scene links
are fixed up during rename but are not newly indexed as AssetRegistry graph nodes.

Focused registry tests cover case-insensitive path/name/tag search, kind filtering, Blueprint/scene
reference repair and reloading/resolution after a move, destination collision rollback, and existing
validation behavior. Collection tests cover save/load, tag round-trip, future-version rejection and
in-memory preservation. `scripts\build.cmd windows-debug` and
`scripts\build.cmd windows-release` passed with CTest **26/26** in each configuration. clang-format
20.1.8, `python scripts/check-format.py`, and `git diff --check` passed. No renderer or dependency
changes.

Limits: reference rewriting supports exact quoted paths in the three ADR-listed formats; rename/move
is one asset at a time. Collections currently support project-relative members and per-asset tags;
tag editing is per selected asset. No GPU thumbnail changes were made. **Pending human verification:**
open the starter project in `fps_editor`, search by name/path/kind/tag, exercise both filters, create and
reopen a collection, tag and collect an asset, use Ctrl+Shift+P for Show References and Rename/Move,
move a Blueprint referenced by a scene, Play/Stop and verify it still resolves, and confirm a failed
destination leaves all files unchanged. Review ADR 0029's metadata and rollback guarantees. No native
GUI check has been performed for this slice.

## R2 issue #10 — Asset Registry (first vertical slice)

ADR 0024 is **Proposed - needs human review**. `resources::AssetRegistry` scans supported image,
mesh, game-object, audio and navigation files under an asset root and assigns existing ResourceManager
stable IDs. It reports size/write-time metadata and exposes dependency/referencer queries from the
manager's existing graph. A per-path refresh updates changed files and removes absent paths; a rename
is intentionally remove-old/add-new, with no redirect persistence or on-disk format change.

`fps_validate_assets <asset-root>` scans and loads each supported resource, validates GameObject
references through the existing resolver, invokes a naming-rule hook, prints errors and exits nonzero
when validation fails. `scripts\\validate-assets.cmd <asset-root>` runs the Release tool. The Content
Drawer's selected-asset Details now shows both **Depends On** and **Referenced By** from the same
ResourceManager graph. `resources.asset-registry` covers scan, graph queries, missing references,
per-file refresh, rename identity and naming-hook failures.

Limits: inventory is in-memory; only resource kinds currently recognized by ResourceManager are
indexed; arbitrary scene/project/config references, persistent redirects, filesystem watching, tags,
registry caching/cooked runtime form and bulk refactoring remain future work. Headless validation is a
first-slice tool rather than a packaged runtime registry. **Pending human verification:** run
`scripts\\validate-assets.cmd projects\\fps-sandbox\\assets` and confirm success; add a deliberately
broken `.fpsobj` under a temporary project assets folder and confirm an `ERROR` line and exit code 1;
open the starter project in `fps_editor`, validate a game-object asset with dependencies, and confirm
both reference directions display in Content Details. Review ADR 0024's path-ID rename policy.

Debug and Release builds + CTest passed **24/24** in both configurations. clang-format **20.1.8**,
`python scripts/check-format.py`, and `git diff --check` pass. `scripts/validate-assets.cmd
projects\\fps-sandbox\\assets` reports 13 supported assets and zero issues. Automated integration
coverage confirms the deliberately broken fixture produces an error and nonzero validator exit.

## R2 issue #9 — Editor architecture (first structural slice)

ADR 0023 is **Proposed - needs human review**. The pinned Dear ImGui 1.91.9b release does not expose
docking APIs, so the dependency remains pinned and the existing manual M3 workspace stays in use.
Native menu construction and command metadata/search now live in `editor-menus.cpp` and
`editor-commands.cpp`; Scene Outliner rendering moved to `scene-panel.cpp`. `AssetEditorHost` owns
stable document-tab identity/selection, with the existing Scene and one open `.fpsobj` Blueprint
presented as Inspector tabs. Existing typed documents still own serialization, dirty state, save
prompts, and unified undo/redo. Ctrl+Shift+P opens a searchable palette whose command ids dispatch
through the same existing menu-action switch. Focused `editor.architecture` checks search, shortcut
metadata, duplicate-id rejection, two-document activation, close/fallback and unknown-id failures.

The extraction is deliberately incremental, not the full issue: Inspector/property widgets, Blueprint
document widgets, Content, viewport interactions, and Play lifecycle remain in `main.cpp`; the
host currently permits only one open Blueprint asset; generic asset-editor implementations, docking,
workspace layouts/settings and broader command callback/plugin APIs remain future issue #9 work. No
`.fps`, `.fpsobj`, `.fpsmesh`, or `.fpsproj` format changed.

Debug `scripts/build.cmd windows-debug` and Release `scripts/build.cmd windows-release` passed with
CTest **22/22** in each configuration. clang-format **20.1.8**, `python scripts/check-format.py`, and
`git diff --check` passed. Native `editor-visual-test.ps1 -ExerciseLayout` and `-ExerciseAssetBrowser`
passed in Debug; the 1024×741 layout capture was visually inspected. The native
`-ExerciseBlueprintWorkflow` attempt did not pass: the workflow opened and saved its test Blueprint,
but its fixed Inspector click left Damage at 30. The same failure is documented by the pre-existing
issue #8 native workflow; this run does not establish whether the tab UI or the harness coordinates
caused the missed edit. **Pending human verification:** click between Scene and Blueprint tabs, verify
each dirty marker independently, use Ctrl+Shift+P to dispatch a menu action, and repeat the Blueprint
damage edit/save/dirty close workflow interactively. Save/Discard/Cancel behavior also needs manual
confirmation after switching tabs.

## R2 issue #8 — Unified editor transactions (first vertical slice)

ADR 0022 records the proposed editor-wide snapshot transaction model as **Proposed - needs human
review**. Scene and open `.fpsobj` Blueprint changes now share one chronological undo/redo stack with
a 128-entry bound. Existing transform, create/delete, rename, hierarchy, and Blueprint property/
component edit commit points feed the shared history. Scoped transactions can group Scene and Blueprint
changes atomically and restore captured values when abandoned. Opening/replacing a Scene or Blueprint
clears history so snapshots cannot cross document identities.

Dirty state still compares current values with the independent saved Scene/Blueprint baselines; undo to
a saved value clears that document's dirty state, and saving leaves history intact. Existing
Save/Discard/Cancel flows remain unchanged. `.fps`, `.fpsobj`, `.fpsmesh`, and `.fpsproj` data formats
are unchanged. `docs/architecture/editor-ui.md` describes the boundary and lifecycle.

Debug `scripts/build.cmd windows-debug` and Release `scripts/build.cmd windows-release` passed with
CTest **21/21** in each configuration. `editor.blueprints` covers cross-document ordering and dirty
baseline restoration, grouped two-document undo/redo, abandoned-scope rollback, branch invalidation,
128-entry bounds, and a deterministic 96-edit mixed-document fuzz-style undo/redo sequence. clang-format
20.1.8, `python scripts/check-format.py`, and `git diff --check` passed.

Native `editor-visual-test.ps1 -ExerciseBlueprintWorkflow` was attempted in Debug but **did not pass**:
the scripted Inspector interaction left weapon damage at 30 instead of changing it before Save. The
app opened the Blueprint and logged a successful save; this failed interaction does not establish that
the new undo stack caused the problem. **Pending human verification:** open the starter project in
`fps_editor`; perform one Scene rename/transform, then a Blueprint property edit; press Ctrl+Z twice
and Ctrl+Y twice to confirm chronological cross-document undo/redo; verify each dirty marker follows
its independent save baseline, saving one document does not change the other, and dirty close/reopen
still honors Save, Discard, and Cancel. Also repeat the Blueprint workflow with the GUI harness after
its Inspector coordinate interaction is corrected.

Limits: transactions are value snapshots for the current Scene and one open Blueprint, not reflected
property deltas. History resets on document replacement, has no history panel, and does not cover
multi-file persistence, collaboration, or other asset-document kinds. ADR 0022's snapshot/grouping
policy and history bound need human review.

## R2 issue #6 — Serialization, versioning & collaboration-safe formats (first vertical slice)

ADR 0021 records the proposed source-text/cooked-payload policy, sequential in-memory migration
contract, scene-local stable-ID guarantees, and deferral of per-entity files. The shared
`engine/scene/versioned-document.*` pipeline is consumed by `.fps` and `.fpsobj`. All scene versions
v1-v7 migrate to the strict current v7 parser; `.fpsobj` v1 uses shared version negotiation and
retains its reflected serialization layout. Existing source files are not rewritten during load.

Scene saves sort entities by stable ID, use classic-locale numbers and round-trip float precision,
and retain fixed record order. IDs remain nonzero and unchanged across migration/save/load, are never
reused in a Scene after deletion, and allocation continues above loaded IDs. Per-entity external
files, cooked formats and framework adoption by `.fpsmesh`, `.fpsproj`, `.fpsnav` and other current
formats remain out of scope.

Tests cover successful migration from each legacy scene version, legacy defaults, invalid/future
version diagnostics, malformed legacy data, stable IDs, deterministic scene order and existing
`.fpsobj` byte compatibility. `scripts\build.cmd windows-debug` and
`scripts\build.cmd windows-release` passed with CTest **21/21** in both configurations.
clang-format **20.1.8**, `python scripts/check-format.py` and `git diff --check` passed. **Pending
human verification:** review ADR 0021's format policy, migration contract, identity guarantees, and
one-file-per-scene deferral; open/save the starter project in the native editor and confirm no
authored scene or Blueprint changes unexpectedly.

## R2 issue #7 — Module & plugin architecture (first vertical slice)

ADR 0020 records a static-first module policy as **Proposed - needs human review**: C++ descriptors
declare module domains, dependencies and asset/editor/runtime contributions; explicit registration
reports duplicate and missing-dependency errors. Audio is the first real contributor (`audio/wav`,
`audio.asset-inspector`, `audio.playback`); the sandbox validates the descriptors and gates its existing
AudioSystem composition on the registered runtime feature. No serialized asset/project format or
dependency changes.

CMake marks editor-only targets and runs a transitive runtime-target boundary check at configure time;
CTest checks the generated graph and verifies a negative runtime-to-editor link fixture. The descriptor
catalogue does not yet manage module lifecycle or enable/disable, and contribution metadata does not
replace the existing ResourceManager importer/editor UI implementations. Dynamic loading, manifest
versioning, hot reload, external plugin ABI and marketplace remain out of scope. Native editor/audio
workflow was not performed for this slice.

Verification: `scripts\build.cmd windows-debug` and `scripts\build.cmd windows-release` passed with
CTest **21/21** in both configurations. Registration tests cover audio contributions, duplicate
module/contribution errors and missing dependencies. `architecture.module-boundaries` checks the
generated CMake graph and confirms its deliberately invalid transitive runtime-to-editor fixture is
rejected; CMake also rejects a violation during configure. clang-format **20.1.8**,
`python scripts/check-format.py` and `git diff --check` passed. **Pending human verification:** review
ADR 0020's static-first decision, inspect CMake domain annotations and confirm the starter sandbox's
audio continues to initialize/play through its existing native workflow.
## Editor UI exposure pass (2026-10-07)

Every runtime capability added overnight that has editable data now has editor UI:
- Collision section (actors, Blueprint colliders, inherited view): Collision Enabled, object
  channel, Responds To channels, physics material. Scene v8 persists these for plain actors
  (ADR 0034, Proposed; v1-v7 migrate).
- Body physics (Dynamic colliders): mass override, linear/angular damping, enable gravity.
  Scene v9 / `.fpsobj` collider fields, applied in `physics::World`, `World::bodyMass` exposes
  effective mass (ADR 0038, Proposed; v8 migrates with defaults). Native check pending.
- World physics + air drag: World Settings > Physics (gravity, air density); Dynamic colliders
  add drag coefficient and initial velocity. Scene v10 (v9 migrates; optional `world-physics`
  record), quadratic drag force per step, shared Player path for editor Play and sandbox
  (ADR 0039, Proposed). Native check pending.
- Built-in shapes: `builtin:cube|sphere|cylinder|capsule|plane` mesh ids (empty = cube),
  procedural meshes cached by the renderer, Create > Shape menu/palette/context menu with
  matching colliders, Static Mesh picker (ADR 0040, Proposed). Native visual check pending.
- Editor placement (edit mode only): per-actor Advanced > "Solid in Editor" (scene v11, v10
  migrates to off) clamps Move-gizmo drags with swept-AABB stop + slide (Alt ignores); End /
  Edit > "Drop to Surface"; footer "Surface Snap" toggle (persisted in the editor layout prefs)
  adds a Move-gizmo centre handle that rests the selection on the surface under the cursor.
  Pure helpers in `projects/fps-editor/placement.hpp`, test `editor.placement` (ADR 0041,
  Proposed). Native check pending. Fix: thin objects overlapping Solid actors (plane through
  table legs) can move out; 0.1 mm contact slop lets flush objects slide. Plane mesh is now a
  closed unit-box slab (Scale Y = thickness) for a clean selection outline (ADR 0040/0041
  amendments).
- Multi-selection (level editor, ADR 0042, Proposed): ordered selection with a primary (last
  clicked). Viewport click / Shift or Ctrl+click toggle / empty click clears; Outliner adds
  Shift+click visible range and Ctrl+click toggle. All selected actors get the outline; the
  gizmo sits on the primary and move/rotate/scale apply to every selection root as one undo
  entry (Solid in Editor clamps with the most restrictive stop). Delete, Duplicate, Copy/Paste,
  Drop to Surface, Unparent, Reset Transform and Frame (F) act on the selection. Details shows
  shared sections with "--" mixed values; edits write only the edited field/axis to all.
  Status bar shows the count. Numeric field reset is now Alt+click (was Alt+double-click).
  Pure helpers `selection-set.hpp`, `multi-edit.hpp`, `clampGroupMove`; test
  `editor.selection`. Native check pending.
- Audio emitter: mixer bus, attenuation curve, priority.
- Legacy World Settings post-process controls (superseded by ADR 0058): exposure, tonemapper,
  contrast, saturation and vignette were saved per scene. v21 migrates them to an Unbound volume.
  HUD and editor UI draw after post-processing.
- Data Table and Gameplay Tags editors (Edit buttons / right-click on the asset) with validated,
  atomic saves (`saveDataTable`, `GameplayTagRegistry::save`).
- Editor Play now reads `bot-tuning.fpstable` like the sandbox (it previously read `bot.cfg`).
Verification: Debug/Release builds, CTest incl. new scene-v8/world/writer/collision tests, strict
GPU tests, format/diff. Pending human verification: native UI walkthrough. Not yet exposed: script
graph and animation graph assignment (needs runtime wiring), joints (runtime only).

## R4 issue #28 — HDR scene color and post-process first slice

The scene renders to RGBA16F when supported (LDR swapchain-format fallback is logged). The
composite pass applies validated `PostProcessSettings` (exposure, None/Reinhard/ACES-fitted
tonemapping, contrast, saturation, vignette) via push constants; defaults are an exact identity.
API: `Renderer::setPostProcess` / `postProcess`. ADR 0032 (Proposed). Verification: new
`renderer.post-process` unit test; strict Debug/Release GPU tests render a graded frame
validation-clean; the default visual capture is unchanged. Pending human verification: try graded
settings visually; there is no editor UI for them yet. Remaining: bloom, AA, AO, SSR, LUTs, volumes.

## R4 issue #24 — Frame-lifetime resource retirement (render graph groundwork)

The renderer now tracks a submission index per frame slot and releases replaced GPU buffers only
after every frame submitted before the release has completed (ADR 0031, Proposed). CPU-skinned
overrides own one buffer per frame slot; `setAnimatedMesh` stages vertices and `render()` uploads
into the current slot right after its fence wait. Per-frame animated updates, override
replacement/removal, imported-mesh and imported-texture revision reloads and UI buffer growth no
longer call
`vkDeviceWaitIdle`. `RendererStats` gains `deviceIdleWaits` (remaining non-shutdown stalls) and
`deferredReleases`.

A graphics-API-free frame graph (`fps_frame_graph`) now orders the scene/HUD/editor-UI passes each
frame, culls unused passes and derives state transitions; `renderer.frame-graph` unit tests cover
ordering, culling, side effects, transitions, lifetimes and invalid graphs.

Verification: strict Debug and Release `--gpu-tests` (validation + synchronization validation)
assert zero device-idle waits across 24 animated update frames and across an in-flight override
replacement, with no validation warnings or errors.

The scene now renders offscreen and a composite pass copies it to the swapchain; the graph's
scene-color transition is an explicit barrier (`graphBarriers`). Strict GPU tests stay validation-
and sync-clean, and the renderer visual capture matched its reference colors.

Limits: transient images are not yet allocated/aliased by the graph; the editor UI font texture upload
still waits for the device; `renderer.cpp` is not split yet. Pending human verification:
watch the animated banner in sandbox/editor Play for flicker or stale frames.

## R2 issue #5 — Property reflection first vertical slice

`engine/scene/property-reflection.hpp/.cpp` adds engine-owned C++20 type/field descriptors with typed
accessors, serialized names, categories, numeric ranges and enum values for every current
GameObject component: Mesh, Collider, Weapon, Animation and AudioEmitter. The `.fpsobj` v1 parser and
writer now enumerate descriptors, validate field types/ranges/enums generically, reject unknown fields,
and preserve checked-in asset bytes. `setProperty` provides generic, range-checked updates. The
Blueprint Inspector enumerates Weapon fields from descriptors; specialized UI for other component
fields and sparse instance overrides remains intact. `bot.cfg` is currently a separate gameplay config,
not a composed component, so is not registered.

ADR 0019: **Proposed - needs human review** (constexpr descriptors vs macros/generator). No dependency
or serialized format version changed. Tests cover descriptor registration/metadata, range and unknown
field failures, component round-trips, checked-in `.fpsobj` byte compatibility, and existing Blueprint
workflows. Debug and Release builds and CTest passed **19/19 each**. Native editor Inspector
interaction was not run.

**Pending human verification:** open `projects/fps-sandbox` in `fps_editor`, open `test-rifle.fpsobj`,
change Weapon fields through the descriptor-driven Inspector, save/reopen it, and confirm values and
existing Play/Stop behavior remain correct. Inspect displayed field labels/ranges and confirm no UI
regression. The ADR approach remains subject to human review.

Limits: this is the first R2 vertical slice, not a migration framework. Inspector controls for Mesh,
Collider, Animation and Audio remain specialized; instance override controls, `bot.cfg`, versioned
property migrations, custom user types and other format conversions are not descriptor-driven yet.

## M4.6 Navigation Foundation — complete (6 October 2026)

`fps_navigation` pins Recast/Detour 1.6.0 and keeps vendor types behind an engine-owned boundary.
The editor resolves world transforms and GameObjectBlueprint colliders, bakes supported static
collision-enabled box colliders, and saves a versioned `.fpsnav` through `ResourceManager` as a stable
`nav://` resource. Data includes generator version, bake settings, Detour tile, debug triangles and a
source signature; changed scene geometry/settings show as Stale in Content. Saving/rebuilding
does not save or mutate the `.fps` scene.

Runtime queries return Detour straight paths with explicit invalid-start, invalid-goal, unreachable
and failed states. Fixed-step path following advances retained waypoint state while leaving collision
to the caller. Viewport **Bake Nav**, **Nav**, and **Route** controls bake the active scene, render the
nav polygons and preview the starter cross-cover path. The sandbox loads an optional matching
`navigation/scenes/starter_arena.fpsnav` and displays a translucent runtime overlay; absent data leaves
normal startup unchanged and stale data is diagnosed instead of displayed.

Verification: `scripts\build.cmd windows-debug --gpu-tests` and
`scripts\build.cmd windows-release --gpu-tests` passed with CTest **20/20** each, including strict
Vulkan core/synchronization validation and renderer-failure tests. `gameplay.navigation` covers Recast
bake, Detour obstacle routing/unreachable/invalid failures, debug triangles, static collision despite
queries-disabled, fixed-step follow tolerance, corrupt/out-of-root/unsupported resources, stale
signatures and ResourceManager serialization round-trip. `editor.assets` covers stale/current Content
Drawer states. `integration.starter-project` bakes and loads the actual starter arena and verifies
byte-for-byte authored-scene preservation. Native `editor-visual-test.ps1 -ExerciseNavigation` passed
in Debug and Release: Bake Nav, successful Route query, sandbox resource load/runtime overlay, and
scene byte preservation. Both editor and sandbox viewport captures were visually inspected.
`python scripts/check-format.py` and `git diff --check` passed.

Limits: one static tile, one fixed agent profile and static box colliders only. Dynamic nav, sphere/
capsule nav obstacles, multiple agent sizes/areas, links, streaming and crowd avoidance remain later
work. M4.7 consumes this foundation through its own gameplay-layer Bot runtime. Path following supplies
desired waypoint advancement but does not replace the caller's Jolt collision/movement policy. Full M4
remains active until M4.8 is complete.

## M4.7 Basic Bot Foundation — implemented; native visual verification pending

`gameplay::Bot` consumes a scene snapshot, validated `BotConfig`, the bot Blueprint's existing
`WeaponComponent`, and M4.6 `NavigationSystem`. Its fixed 60 Hz simulation uses explicit Idle,
Navigate, Engage and Defeated states. Physics raycasts gate target acquisition and firing; when sight
is lost, the bot only navigates toward the last position it actually saw. Reaction delay and
deterministic angular aim error come from `assets/bot.cfg`; weapon cadence, ammunition, raycast damage,
target health and death use the existing `Combat` path.

The starter arena authors `StarterBot` as a Scene instance of `gameobjects/starter-bot.fpsobj` with
its weapon configuration in that Blueprint. Sandbox and editor Play instantiate the same Bot runtime.
Sandbox loads matching baked navigation or bakes a transient tile from the resolved scene; editor Play
bakes the isolated runtime copy. Both update the visible runtime entity from the bot's physics pose.
Design and ownership limits are in `docs/architecture/bots.md` and ADR 0017.

Debug `scripts\\build.cmd windows-debug` and Release `scripts\\build.cmd windows-release` pass with
CTest **18/18** in both configurations. `integration.starter-project`
checks bot Blueprint resolution, route movement around center cover, blocked perception, configured
reaction time, zero-vs-large aim error, Combat damage, and invalid bot configuration. clang-format
20.1.8, `python scripts/check-format.py`, and `git diff --check` pass. Native visual checks remain
pending.

Limits: one bot and static single-tile navigation. The bot targets authored damageable practice
targets; its Combat health snapshot is separate from the player's Combat state. This is not a
player-versus-bot mode and does not add shared health ownership, behavior trees, crowd avoidance, or
human-like behavior. **Pending human verification:** launch the sandbox, press Space, observe the green
Starter Bot move and fire at the arena targets; open the starter project in `fps_editor`, use Play,
observe the runtime bot, then Stop and confirm the authored scene is unchanged. Visually inspect bot
movement and target response in both applications.

## M4.8 Packaged Sandbox — partial implementation; milestone acceptance pending

`scripts\package.cmd [windows-debug|windows-release] [output-directory]` creates a relocatable
loose-file package from the selected CMake build output (default Release). It contains
`fps_sandbox.exe`, all 11 compiled SPIR-V shader stages, the generated checker texture, and the complete
build-tree starter project with scene, Blueprint assets, bot/player/weapon configuration, WAV audio,
and animated mesh. `fps_package_nav` resolves the project scene and Blueprints and writes a matching
versioned `.fpsnav` into the staged project; source/build project data is not modified. The packager
inspects executable imports and copies the installed Release MSVC CRT DLLs. SDL3, Jolt, miniaudio and
Recast/Detour are static. No editor executable or ImGui is included. Debug packages are developer
smoke artifacts; the non-redistributable debug CRT is not bundled. No cooking, archive, installer or
patching is included.

The sandbox locates the project beside its executable, not from the current directory. Missing
manifest, asset directory and startup scene diagnostics name the expected path. In `--no-render` mode
the application still loads/logs the packaged project and scene while skipping GPU initialization.
`integration.package-smoke` builds a package from build output in a temporary path containing spaces,
launches from an unrelated working directory, verifies project/scene startup and required runtime
payloads, confirms the editor is absent, then hides the startup scene and manifest in separate runs
and checks nonzero exit plus actionable diagnostics. This is headless packaging/startup verification,
not a claim that the playable rendered loop or audio was visually/audibly checked in the package.
Verification: `scripts\build.cmd windows-debug` and `scripts\build.cmd windows-release` pass with
CTest **19/19** each; package smoke confirms Release MSVC CRT collection. clang-format 20.1.8,
`python scripts/check-format.py`, and `git diff --check` pass. Strict GPU CTest and rendered package
play were not run for this slice.

Design/ownership: `docs/architecture/runtime.md` and ADR 0018. **Pending human verification:**
1. Run `scripts\package.cmd windows-release` and launch `dist\fps-sandbox\fps_sandbox.exe` from a
   different working directory on a clean supported Windows x64 machine with no checkout, editor,
   build tools, developer preferences or credentials available. Confirm startup works with the
   machine's supported Vulkan driver and Windows components; confirm missing required runtime
   dependency diagnostics where the OS permits reporting them.
2. In the rendered package, verify the authored arena, animation, nav overlay, and audio emitter;
   press Space, walk/look/fire/reload, observe the Starter Bot engage, pause/resume with P, restart
   with F, return with Q, then quit with X/window close. Confirm there are no source-tree paths in
   logs and that moving the package to a path with spaces still works.

## M4.5 Audio Foundation — accepted (6 October 2026)

`ResourceKind::Audio` loads bounded uncompressed PCM16 mono RIFF/WAVE through ResourceManager. Decoded
`AudioClip` snapshots carry sample rate, one channel, frame count and derived duration; 16 MiB source,
30 second duration and 8–192 kHz bounds are enforced. Audio IDs, lifecycle, immutable reload snapshots,
cache accounting, diagnostics and Blueprint dependency edges use the M4.1 manager.

`fps_audio` owns 32 generation-checked voices, playback/one-shot/loop/stop/pause/resume/completion,
master/per-voice gain, and deterministic inverse-distance attenuation/equal-power panning. The private
static miniaudio 0.11.22 backend uses a try-lock fixed-array callback; unavailable/disabled devices
remain safe. `AudioEmitterComponent` is Blueprint-authored and has no serialized playback state. The
starter arena includes a firing shot WAV and a looping positional emitter; sandbox/editor Play controls
runtime playback. The Content reports audio metadata/diagnostics and Blueprint Inspector edits
emitter properties. Architecture/dependency details: `docs/architecture/audio.md`, ADR 0015 and
`LICENSES.md`.

Verification: `scripts\build.cmd windows-debug --gpu-tests` and
`scripts\build.cmd windows-release --gpu-tests` passed with CTest **19/19** in each configuration,
including strict renderer and renderer-failure suites. `python scripts/check-format.py` and
`git diff --check` passed. Native starter-project editor Play/Pause/Resume/Stop checks passed in Debug
and Release and confirmed the authored scene is preserved. Focused resource/runtime/Blueprint/starter
tests cover WAV decoding/reload, headless voice state, stale handles, spatial math, a real combat-shot
request, emitter resolution/start/stop and byte-for-byte scene stability. The project owner reports
physical audio-device acceptance **PASS**: `rifle-shot.wav` was audible when firing; `signal-loop.wav`
was audible and changed perceived level with distance; pause/resume behaved correctly; and returning
with Q stopped the looping playback. M4.5 acceptance is complete; this user-reported listening check is
distinct from the automated/offline tests above.

## M4-VS1 Starter FPS Vertical Slice — complete

`projects/fps-sandbox/starter.fpsproj` is the canonical editable reference project. Its
`scenes/starter_arena.fps` is a version-7 scene with 15 Scene entities; the floor, walls, cover,
three targets, banner, signal and starter bot use ResourceManager-backed `.fpsobj` Blueprints.
CMake copies this source project beside the development executable as
`starter-project/` for local runtime launches; this remains the sandbox workflow, not M4.8 packaging.

The sandbox loads the manifest's project-relative asset root and startup scene, resolves the same
Blueprint instances for Renderer and the scene-driven Jolt world, and uses the existing Player and
Combat systems. `rifle-a.fpsobj` and `rifle-b.fpsobj` are actual weapon Blueprints selected at launch
with `--weapon rifle-a|rifle-b`. They share Combat but differ in damage, cadence and magazine size.
Player health is intentionally minimal: falling out of the authored arena is lethal; health reaches
zero and F explicitly resets player/weapon/target state. No other player damage source is present.

The startup view shows the authored arena. Space starts; P pauses/resumes; F restarts; Q returns to
the start state. The existing renderer HUD reports crosshair, player/target health, ammo and hit/reload
feedback. The M3 editor opens the project through **File > Open Project...**; its existing Outliner,
Inspector, Content, Scene save, Play/Pause/Stop and runtime-copy workflow remain in use. No
editor-specific starter mode or serialized player/controller subsystem was added.

`integration.starter-project` covers project/scene load, all-instance Blueprint resolution, two
runtime weapon variations, shooting/damage, reload, target death/reset, movement/collision, player
fall-death/reset, and project scene save/reload. `core.command-line` covers weapon selection and the
new pause/return bindings. The native window test covers authored cover collision, start, movement,
jump, reset, pause/resume, return, capture and window lifecycle. The editor native check opened the
starter manifest, played/stopped, and verified byte-for-byte authored scene preservation. The renderer
visual check captured and inspected the project arena, target checker contrast, floor/background and
clean Vulkan shutdown.

Verification: Debug build + CTest **14/14**; Debug `--gpu-tests` **16/16**; Release `--gpu-tests`
**16/16**. Native sandbox window passed in Debug. Starter-project editor Play/Stop passed in Debug and
Release. Starter arena visual capture passed in Debug. `python scripts/check-format.py` and
`git diff --check` passed. Both GPU suites required and used Vulkan validation and synchronization
validation; no renderer tests were skipped.

Known limits: start/pause prompts are communicated in the application title bar; there is no generic
menu UI, settings screen, player weapon switching during a session, incoming enemy fire, partial fall
damage, or bot system. Player death comes only from leaving the arena; the project remains a local
development sandbox and is not a packaged executable.

## M4.4 Animation Foundation — implementation complete

`resources::Mesh` now has typed skin influences, retained skeleton joints/parents, inverse bind
matrices and named clip tracks. `.fpsmesh` v2 persists this bounded extension while the decoder keeps
v1 static assets readable. The existing private cgltf importer accepts one active skin/mesh node,
`JOINTS_0` / `WEIGHTS_0` (up to four influences), up to 256 retained hierarchy nodes, and named LINEAR/
STEP translation/rotation/scale clips. Invalid joints/weights, malformed clip data, unsupported
extensions, multiple/mixed skinned mesh nodes and unsupported interpolation/accessor features fail.

`scene::AnimationComponent` is a typed `.fpsobj` component containing clip, speed and loop only.
Resource resolution confirms the selected clip exists on the referenced skeletal Mesh. Scene files
continue storing stable Blueprint references, not animation time. `animation::AnimationSystem` owns
explicit-delta playback per stable entity ID, supports independent play/pause/stop, quaternion
rotation interpolation, skin matrices and CPU vertex/normal deformation. The existing editor Play
runtime and project sandbox feed deformed vertices to persistent entity-specific renderer buffers;
Vulkan is still private. Blueprint Inspector exposes clip selection and metadata, and the instance
Inspector shows inherited animation settings.

The original project-authored `Waving Starter Banner` is a low-poly 3-joint flag mesh with a looping
`wave` clip. It is authored in the starter arena as a Blueprint instance. Its source generator is
`scripts/build-animated-flag.py`. Editor Play/Pause/Resume/Stop and sandbox runtime are real consumers.

Verification: Debug and Release builds + CTest **15/15 each**; strict Debug and Release Vulkan CTest
**17/17 each** (both core and synchronization validation enabled). Native sandbox window checks passed
in Debug and Release, including start/pause/resume/return while the animation runtime was active.
Starter-project editor native Play/Pause/Resume/Stop passed in Debug and Release with byte-for-byte
authored-scene preservation. The animated Play viewport captures were visually inspected in both
configurations. `python scripts/check-format.py` and `git diff --check` pass.

Limits: one skinned mesh node/skin, four influences, 256 retained hierarchy nodes; TRS skeleton nodes
only. No animation graphs, blending, root motion, events, IK, retargeting, compression, GPU skinning or
timeline UI. CPU deformation is intended for the tiny starter asset. Renderer vertex updates currently
wait for device idle for correctness, so this is not a general high-throughput animation performance
claim. Exact imported-triangle collision remains deferred.

## M4.2 Data-Driven Gameplay — implementation complete

`scene::GameObjectBlueprint` stores reusable typed composition in version-1 `.fpsobj` resources.
The closed initial component set is `MeshComponent`, `ColliderComponent` and `WeaponComponent`;
each has explicit fields and validation. Scene v7 entities can hold a `GameObjectInstance` reference
and sparse, typed `WeaponComponent` overrides. Transform, scene-local entity ID and hierarchy remain
instance state. Scene v1–v6 files continue loading as legacy inline entities. Scene-backed runtime
resolution adapts mesh/collider values onto the runtime Entity copy consumed by renderer/physics;
weapon values remain typed composition consumed by Combat.

`ResourceManager` owns bounded `.fpsobj` source snapshots at stable `gameobject://` IDs and shares
its lifecycle, cache, diagnostics, reload and dependency persistence with image/mesh resources.
Blueprint parsing/validation stays in `engine/scene`; malformed documents and missing/unavailable
component resources become Failed manager resources. Mesh/image references resolve through the same
manager and register Blueprint dependency edges. No separate object registry or editor authoring UI
was added.

The sandbox and editor Play paths resolve `projects/fps-sandbox/assets/test-rifle.fpsobj` to a typed
`WeaponComponent`. `Combat` continues to implement cadence, firing, ammunition, reload and damage.
Version-1 `weapon.cfg` remains a compatibility loader to that same component; it is no longer the
sandbox runtime definition. Validation, Save/Load round-trip, unknown versions/components, missing
dependencies/recovery, scene instance serialization/overrides, explicit reload and two runtime weapon
variants are covered by `gameplay.game-objects`, `integration.player` and `editor.assets`.

Verification: Debug and Release builds and CTest **12/12 each** passed. Native editor PlayTuning
passed in Debug and Release: invalid player data rejection, missing Blueprint rejection, repaired
data, a second-session component reload, Pause/Resume/Stop. `python scripts/check-format.py` and
`git diff --check` pass. Strict renderer `--gpu-tests` were not run: renderer/GPU behavior was not
changed; the editor’s existing Vulkan window path was exercised by PlayTuning. M4.3 authoring
details are recorded below and in `docs/architecture/game-object-composition.md`; M4.2 design is in
ADR 0013.

## M4.3 Prefabs / Reusable Game Objects — editor vertical slice

The existing `.fpsobj` `GameObjectBlueprint` is now authored through the M3 editor. Content
offers **New Blueprint**, **Open Blueprint**, **Instantiate in Scene**, and ResourceManager reload for
game-object assets. The Blueprint Inspector edits the typed Mesh, Collider and Weapon alternatives,
validates component uniqueness/ranges, and saves/reloads the same manager-backed project resource.
Supported component add/remove and typed edits participate in the Blueprint document's bounded
snapshot undo/redo history.

Instantiation creates a regular stable-ID Scene entity named from the Blueprint, preserving its
project-relative resource path, instance transform and sparse typed overrides. Outliner classifies it
as a Game Object. The instance Inspector shows inherited Mesh/Collider/Weapon values and lets users
set/clear only M4.2's typed Weapon override fields. Rendering and Play resolve the resource into copies;
Blueprint changes therefore propagate to inherited values, while explicit overrides remain retained.
Scene serialization stays at v7. Blueprint/Scene dirty baselines and save operations are independent;
Blueprint close/replacement and Scene close/replacement route through Save / Discard / Cancel.

Focused `editor.blueprints` coverage verifies document creation, validation, save/reopen through
ResourceManager, property/component undo/redo, duplicate rejection, scene instance serialization,
Blueprint default propagation, explicit override preservation, invalid edits and missing dependency
failure. `editor.assets` exercises `.fpsobj` identity/validation/reload alongside the existing browser.
The native `editor-visual-test.ps1 -ExerciseBlueprintWorkflow` path opens a real `.fpsobj`, edits a
weapon field through the Inspector, saves it, selects it in Content, instantiates it, saves the
Scene while the Blueprint document is still open, closes the Blueprint, inspects inherited instance
values, checks dirty Blueprint close Cancel/Save, and verifies Play/Stop authored-file preservation.

Verification: `scripts\build.cmd windows-debug` and `scripts\build.cmd windows-release` passed;
CTest **13/13** in each configuration. The native GUI path passed in Debug and Release, including a
real Inspector edit/save, Content instance creation, Scene save with the Blueprint still open,
inherited instance display and Play/Stop file preservation. `python scripts/check-format.py` and
`git diff --check` passed. The native screenshots (`m43-blueprint*.png`) were visually inspected.
Strict renderer `--gpu-tests` were not run because this slice did not change renderer code; native
editor validation reported zero Vulkan validation errors/warnings.

Known scope: this vertical slice uses the M4.2 single-entity Game Object composition; multi-entity and
nested Blueprint graphs remain out of scope. Mesh/image references are project-relative typed paths
entered in the Inspector and validated through ResourceManager, rather than asset-picker widgets. The
native GUI scenario automates dirty Blueprint close Cancel/Save but does not click the Blueprint
Discard button; the code path uses the same guarded replacement modal. Focused document tests cover
dirty transitions and save baselines.

## M4.1 Resource / Content Foundation — implementation complete

`engine/resources::ResourceManager` supplies project-scoped stable IDs (`kind://normalized/path`),
explicit Missing/Loading/Ready/Failed transitions, bounded synchronous CPU caching, immutable
snapshots, revision-aware reload/invalidation, diagnostics and dependency tracking. IDs are rebuilt
from existing scene paths, so Scene/project serialization did not change. The versioned
`.fps-resource-index` persists relative importer provenance and imported dependency edges; linked
folder paths remain in editor preferences only. Static glTF external buffer paths are revision
dependencies, and active scene mesh/image pairs rebuild dependencies after project/scene load.

The renderer consumes manager snapshots and refreshes bounded GPU caches by resource revision before
recording frame commands. Resource failures log actionable errors and omit only the failed actor.
Content validation/details show stable IDs, origin/provenance, state and errors; Reload invokes
the same engine manager. Detailed design, ADR 0012 and checks are recorded in
`docs/architecture/resources.md`, `docs/decisions/0012-resource-identity-and-lifecycle.md`, and
`docs/agent/validation-resource-foundation.md`.

## M3 polish audit and implementation — 2026-10-05

The previous M3 implementation already had scene snapshots for toolbar/gizmo/structural edits, per-actor
tint/texture, real GLB/glTF geometry, linked-source browsing and dirty-scene Load/Exit prompts. Missing
polish was Inspector transaction history, common image/material import, thumbnails, and project/scene
document flow. The renamed `SPECIFICATION.md` was read completely and is the source for this final M3
acceptance audit; see `docs/agent/validation-editor-m3.md`.

Inspector edits to Name, Transform, Tint and Collider now form scene-history transactions (one snapshot
per committed interaction, including consecutive edits). Undo/Redo restores actual `Scene` values. A
saved-scene baseline comparison clears `* Unsaved` when undo returns to saved content. Inspector history
and serialized scene comparison are exercised by the native interaction harness.

Images now use the existing resource/import/render path for bounded BMP, PNG and JPEG. PNG/JPEG decode
uses a pinned, private stb_image implementation; glTF import carries one shared opaque base-color factor
and optional external image where supported. Renderer caches remain renderer-owned, project-root keyed,
bounded and synchronous at GPU upload. Asset tiles show asynchronously generated 24×24 image/model
previews; decode/import failures keep status tiles and do not fail the editor.

Versioned `.fpsproj` manifests hold project-relative asset root and startup scene. File actions support
Create/Open Project, Open Scene and Save Scene As; Save As updates startup-scene metadata. Open/Load and
exit preserve Save/Discard/Cancel. Project roots are applied to the asset browser and renderer. Scene
saves now preserve the old document if replacement fails, including Windows existing-file saves.

Final verification recorded after this slice: Debug and Release GPU CTest suites **11/11 each**; native
Inspector transaction, unsaved scene/project, project creation/open, Save As, Open Scene/reload,
Hierarchy, Play tuning, Editor tools and GLTF-model/JPEG-texture drag workflows passed in the tested
configurations. Native asset previews/PNG/JPEG validation and invalid/unsupported diagnostics passed;
GPU image upload had zero validation messages. `SPECIFICATION.md` M3 criteria are mapped below. M4.1
resource-foundation progress and evidence are recorded in `validation-resource-foundation.md`.

## Current slice: hierarchy/parenting and configured Play — 2026-10-05

Scene v4 introduced stable parent ids/local transforms; scene v5 added a relative `.fpsmesh`
reference and v6 a texture path, while v1/v2/v3 still load as root entities. The Outliner
is a collapsible tree and Details has a Parent selector. Attach/detach preserves world pose,
parent edits propagate translation/rotation/scale, and deleting a parent detaches surviving children
at their world poses. Reparenting participates in Undo/Redo. Picking, gizmos, framing, collision
overlays, render submission and Play physics consume resolved world transforms. Cycles, missing
parents and unsupported shear fail explicitly; rejected edits retain the original scene.

Play reloads executable-relative `assets/player.cfg` and `assets/weapon.cfg` each session, using
the existing strict loaders. Initialization publishes the runtime only after both configs and the
scene succeed; a failure reports the exact cause in Output Log and leaves editing available. HUD
reload progress uses the loaded duration. Native checks exercise config failure/recovery, changed
ammo on a second session, keep-world parenting, tree rows, Undo/Redo and Play/Stop preservation.

Remaining limitations: non-static glTF features and advanced PBR maps/materials are unsupported;
hierarchy resolution is intended for small scenes and is not cached.
See `validation-editor-m3.md` and ADR 0009 for checks and transform/serialization boundaries.

## M3 editor UI and interaction

The professional editor workspace and its final visual verification are summarized in
`docs/agent/validation-editor-ui-visual.md`. The native Win32 menu, shared style/icon system,
responsive Outliner/Inspector/Content, panel persistence, viewport tools, and bottom dock are
implemented. Viewport and Outliner selection remain synchronized with the Inspector; edits preserve
M3 transaction history and authored-scene behavior. The validation report records remaining editor
limitations; the next milestone does not include another visual redesign.

Editor camera navigation and transform tools: RMB fly (WASD, Q/E, Shift), MMB pan, wheel zoom,
Alt+LMB orbit, F frame; W/E/R select Move/Rotate/Scale with world-axis arrows, world-axis rotation
rings and local-axis scale boxes (Shift = uniform). Rotation is a real transform: `core::Mat4
modelMatrix` takes Euler radians and `Entity` carries `rotation`; the scene format is version 2
(version 1 still loads). Rotation/scale gizmos and navigation are covered by `core.scene` unit tests;
the native harness confirms move/rotate/scale drags, Esc cancel, Play/Stop, flight/pan/zoom/orbit/frame.
## Editor polish: snapping, world/local, undo/redo

The viewport toolbar now has a **World/Local** toggle (`X`), an editable **snap step** (`.5` m default,
`C` toggles it off/on; rotation snaps to the same step in radians, scale snaps to the step), and
**Undo/Redo** buttons (`Ctrl+Z` / `Ctrl+Y`, `Ctrl+Shift+Z`). `EditHistory` keeps a 128-deep
snapshot stack of the whole scene; moves/rotates/scales commit one entry on drag release, and
Add/Delete commit on the action. `Local` rotates Move/Scale gizmo axes with the entity while `World`
keeps them fixed. Snapping and local-axis math are unit-tested; toolbar renders and the editor passes
its native visual check. Debug and Release pass 10/10 with `--gpu-tests`; formatting passes.

Still open: gizmo snapping typed per axis.

## Physics/collision authoring + scene-driven Play

Scene format v3 adds a per-entity `Collider` (None/Box/Sphere/Capsule, Static/Kinematic/Dynamic,
blocks-movement, hitscan-target, target id) with save/load and version-1/2 migration. `physics::World`
gained a scene-entities constructor: each collider-enabled entity becomes one Jolt body placed at
the entity transform (Euler rotation, box/sphere/capsule shapes), damageable targets use the target
layer, and raycasts report both the target id and the source entity id. `Player` and `Combat` gained
scene constructors so **Play runs over the authored colliders/targets**, not the hardcoded arena;
scene targets keep their authored ids to the HUD. The editor Details panel exposes a Collision
section, and a viewport toolbar toggle draws collider wireframes (cyan = blocking, red = target,
grey = non-colliding) that follow edited transforms.

`core.scene` covers collider round-trip, v1/v2 migration and collider rejection; `integration.player`
covers scene-authored bodies (floor support, target entity/id on hitscan, collider-less actors
ignored) and scene-driven Play hitting authored boards. The native harness toggles the collision
overlay and confirms wireframes are drawn (Debug). Debug and Release pass 10/10 with `--gpu-tests`;
formatting passes. Kinematic/dynamic colliders are authored and built but not yet exercised by a
gameplay test. The configured Play follow-up above replaces default-only tuning.

## M0 scope

Implemented: CMake/Ninja Debug and Release presets, MSVC bootstrap, pinned logging dependency,
strict project warnings, formatter configuration/check command, Git ignore policy, core-only
startup/shutdown executable, validated CLI, CTest unit/process integration tests, and Windows CI
configuration with test/artifact collection.

Local verification results are recorded in `docs/agent/validation-m0.md` after checks run.
Remote CI execution requires a GitHub repository and push; adding workflow YAML is not a
claim that a hosted run has passed. No commit or remote is created automatically.

## Current slice: SDL3 application shell

SDL3 3.2.28 is pinned and statically linked behind `fps_platform`. Default launches open a
resizable native window and run until close/quit; `--frames N` bounds test launches. Window
events include resize, focus, minimize/restore and close. CTest adds dummy-video lifecycle/event
coverage and bad-driver startup failure. An opt-in native desktop smoke test verifies persistence,
resize/minimize/restore and user-style close. `fps_application` combines core/platform; core-only
tests do not need SDL initialization. See `validation-window-shell.md` for recorded results.

## Current slice: timing and action input

Engine-owned actions now track held/pressed/released state; CLI `--bind action=button` provides
validated initial overrides. Window events translate keyboard/buttons and captured relative motion.
Tab toggles capture, Esc releases it, and focus loss/minimize clears input and releases capture.
Core timing uses a steady clock and a 120-sample rolling history with real versus 250 ms-clamped
deltas; live title diagnostics show timing/input state. Task 6 below adds fixed-step simulation.
The build launcher now checks all nonzero tool exit codes, including negative linker failures.
See `validation-input-timing.md` for verified checks and remaining manual steps.

## Current slice: Vulkan bootstrap

Default launches present a blue clear frame using a real Vulkan render pass. Backend owns
instance/device/swapchain, two synchronized frame slots, per-image presentation semaphores,
image views/framebuffers and command resources. Resize/out-of-date recreates safely; minimized
and zero-sized windows skip rendering. GPU resources finish/destroy before the SDL window.
Vulkan-Headers 1.3.296 is pinned; runtime functions load through SDL from the installed driver.
Optional Khronos core/synchronization validation is enabled when available. `--require-validation`
is strict; `--no-render` explicitly selects the SDL-only shell and is used in headless tests.

The owner approved Vulkan SDK 1.3.296.0 installation for validation. Debug/Release with
`--gpu-tests` passed 6/6 CTest suites in both Debug and Release, including real GPU failure/recovery
checks. Screenshot inspection confirmed a uniform blue 1280×720 image. See
`validation-vulkan-bootstrap.md` for exact checks, failure paths and limitations.

## Current slice: mesh and camera

Task 5 now renders an original 24-vertex/36-index cube mesh reused for a floor and five objects.
GLSL vertex/fragment shaders provide directional plus ambient lighting, pushed MVP/tint data and
a real graphics pipeline. Each swapchain image owns its depth image/memory/view. Depth ordering,
resize/recreation, camera projection and preview controls are tested. WASD/Shift translate the
camera; captured mouse changes yaw/pitch. This original preview translation is replaced by Task 6 below.

`glslc` from SDK 1.3.296.0 is now a build-time requirement, installed in CI at that pin. Generated
SPIR-V lives executable-relatively in `shaders`; runtime has actionable file validation. Debug and
Release pass 7/7 tests, including strict synchronization checks and missing/invalid shader recovery.
Scene/depth screenshots were inspected; native W/capture/focus/resize controls passed. See
`validation-mesh-camera.md` for exact facts and limitations.

## Current slice: M1 material/texture capability

Completed locally: versioned original checker source builds a BMP, bounded/root-confined SDL import
returns engine-owned RGBA8, and Vulkan stages/copies/barriers a real sRGB texture. One shared material
descriptor serves six tinted/UV-tiled draws; startup upload is not repeated per frame or resize.
No dependency pin changed. Runtime needs both `assets` and `shaders` beside the EXE.

Debug/Release pass 8/8 CTest suites, including image bounds/pixels/path/failure checks and strict
GPU texture/resize/partial-init recovery. The 1280×720 screenshot was inspected; visible checker
contrast, depth ordering and zero synchronization errors/warnings passed. Native movement/capture/
focus/resize also passed. See `validation-material-texture.md` and ADR 0006 for evidence/limits.
The owner also confirmed the prior mesh/camera slice working before this texture task.

## M1 local delivery complete

All M1 deliveries and local exit checks now have actual consumers and passing evidence. Hosted
CI and other hardware remain unverified; this does not claim full renderer/resource-system scope
or a distributable product. General mesh/image import, cache/reload, debug geometry/shadows and
scene serialization remain later capabilities.

The owner confirmed the material/texture scene working before Task 6 began.

## Current slice: M2 / Task 6 physics and player

Implemented: reviewed/pinned Jolt 5.3.0, engine-owned World PImpl, shared original arena data for
rendering and ten static collision boxes, standing virtual capsule, gravity/jump/grounding, 60 Hz
fixed ticks with bounded catch-up, interpolated eye camera, yaw-relative normalized walk/sprint,
press-command buffering/focus cancellation and F reset. Version-1 runtime player.cfg provides
validated speed/jump/gravity/sensitivity/inversion tuning. Project composition moved out of core
source so the core library remains independent of gameplay/physics. Formatting now covers gameplay.

Debug/Release pass 9/9 CTest suites. Actual Jolt tests cover floor/wall/landing/no air jump, identical
physical state at 30/60/120/144 render Hz, focus/reset/commands/look and invalid data. Strict GPU
tests remain clean, including corrupt/future/non-finite player tuning recovery. A 1280×720 enclosed
arena screenshot from the player eye was inspected; texture/depth/core/synchronization passed.
See `validation-physics-player.md` and ADR 0007 for exact evidence and dependency/build review.

**Resolved M2 acceptance:** the automated native input check remained blocked by Windows
foreground-focus policy, so no test bypass was added. The owner manually confirmed movement,
collision, jump/reset, and combat/reload; `validation-m2-signoff.md` records the evidence and M2
exit sign-off. This historical slice is complete and M3 work proceeded after that sign-off.

## Current slice: M2 / Task 7 hitscan combat

Implemented: versioned `assets/weapon.cfg` (damage/interval/magazine/reserve/reload/range), Jolt
raycast that returns world-vs-target hits, three target boards sharing one arena source for render
and collision, per-hit damage with single-death idempotence, simulation-time cadence, ammo, manual
and empty-triggered reload, a real crosshair/hit-marker overlay pipeline and target tint feedback.
`Combat` ticks inside the same 60 Hz fixed step as movement; frame-rate never drives cadence.

Debug/Release pass 9/9 CTest suites. `integration.player` uses actual Jolt raycasts to prove
one-shot one-hit, sustained-fire kill exactly once, ammo/reload math, world-geometry blocking and
invalid weapon config rejection/recovery. Strict GPU lifecycle tests still pass and the 1280×720
player-eye capture was inspected: crosshair, three targets, texture/depth and clean synchronization.
See `validation-hitscan-combat.md` and ADR 0008.

Owner confirmed movement and combat/reload manually; scripted native input remains blocked by the
Windows foreground-focus gate. A compact original bitmap-digit HUD now draws ammo `mag/reserve` and
summed target health, with crosshair/hit/reload feedback. See `validation-m2-signoff.md`: the contract
M2 exit criteria and first-sprint Task 8 acceptance are satisfied and M2 is the reference project.

## M3 slice (a): engine-owned scene model + versioned save/load

`fps_scene` provides stable-id `Scene`/`Entity`/`Transform` values (no serialized pointers), explicit
create/destroy/find, and a version-1 `fps-scene` text format with atomic temp-then-rename save,
strict version/field/range validation and corrupt/unknown-version rejection. `Scene::defaultArena()`
expresses the concrete floor/objects/walls/targets as editable entities, and startup performs a real
save→load→log round-trip consumer. Debug/Release pass 10/10 CTest suites (new `core.scene`). Driving
render/physics from the loaded scene, and the ImGui editor shell, are the next slices.

## M3 slice (b): editor shell + ImGui

Dear ImGui 1.91.9b (MIT, pinned) is admitted as a private editor-only library compiling core only
(no SDL/Vulkan backend). The renderer gained a real Vulkan UI pipeline (`ui.vert`/`ui.frag`, RGBA
straight-alpha blend, per-frame dynamic vertex/index buffers, sampled atlas) exposed as engine-typed
`UiVertex` + `setUiTexture`/`drawUi`, so ImGui and Vulkan never meet in the public API. A new
`fps_editor` executable shows a Hierarchy and Inspector over `fps_scene`, with mouse-driven selection,
position/scale/tint editing, Add box, Delete and Save. Debug/Release build; the strict GPU suite
exercises the UI upload/draw path with zero validation errors (10/10 with `--gpu-tests`).

Panels use fixed Once positions (Hierarchy left, Inspector right) and the editor camera frames the
arena. A captured editor window was inspected: both panels, all 13 entities, Add box/Save and the
scene with red targets render correctly; text is crisp. (`tests/integration/editor-visual-test.ps1`.)
A zero-DeltaTime ImGui assert found on first run was fixed with sub-millisecond timing. The renderer
gained `setScenario` so the viewport draws the editable `Scene` entities each frame (empty restores
the built-in confirm-scene), and the editor camera now sits inside the arena: dragging Position/
Scale/Tint/Add/Delete updates the viewport live.

**Play now runs the real first-person game inside the viewport** (slice c2): Play instantiates the
`Player`/combat controller over a value copy of the authored scene; the eye camera drives the
viewport, WASD/mouse/Space/LMB map through the shared `InputState`, mouse capture engages, and the
HUD (crosshair/ammo/hit, target tints) shows. Stop discards the runtime copy + controller and
restores the authored scene; editing/Add/Delete/Save stay disabled during play. `Window::setKeySink`
exposes raw SDL key transitions for future ImGui text input. Remaining slice (c3): drive ImGui
text/keyboard input (entity rename) and target selection tweaks. The editor is now a contained-viewport
layout (toolbar left, inspector right, status bottom) and `Renderer::setViewportRect` confines the 3D
scene to the center rectangle, so panels frame the game like a typical engine editor. Viewport
click-to-capture was clarified: capture is engaged by clicking the viewport and held until Esc, rather
than fighting the cursor every frame.

## M3 slice (d): selection highlight, in-UI save/load, docs

The editor highlights the selected entity in the viewport via `Renderer::setSelectedEntity`, offers
Save/Load to a versioned scene file with in-panel success/failure messages (a failed load leaves the
authored scene untouched), and the strict GPU suite now covers the scenario/selection/constrained-
viewport path with zero validation errors. Play/Stop, the contained viewport, auto-capture, HUD
containment, reload progress, fixed non-collapsible panels, F10/Esc exit and ImGui keyboard text
input (entity rename) are all working.

## M3 local status and next

M3 now includes hierarchy, selection/transforms, entity/collider editing, transactional Inspector
Undo/Redo, scene/project Save/Open, linked-source Content, static GLB/glTF and BMP/PNG/JPEG
image/material import, cached image/model thumbnails, isolated Play, and Save/Discard/Cancel
protection. M3 acceptance in `SPECIFICATION.md` §11.3 and relevant §6.4/§6.5/§8.1–§8.3 criteria passed
in local unit/integration/native runs. Unsupported animation/advanced materials/multi-select remain
documented scope limits. The editor remains a developer tool; Dear ImGui is editor-only.

## Editor UI visual-system pass (closed 2026-10-06)

Editor-only visual redesign and stabilization: shared style system (`editor-style.hpp`), native Win32
menu (`native-menu.hpp`), Fluent system icons, whole-pixel layout, redesigned Outliner/Inspector/
Content. Final verification: Debug and Release builds, CTest 10/10 each, native GUI harness
9/9 modes on Debug and 9/9 on Release, clang-format and `git diff --check` pass. Renderer, physics
and gameplay are unchanged. Details and intentional limits: `docs/agent/validation-editor-ui-visual.md`.

## Revised roadmap after M3

- **M0 — Foundation:** complete.
- **M1 — Renderer / 3D:** complete.
- **M2 — Playable FPS:** complete; owner manual confirmation is recorded in
  `validation-m2-signoff.md`.
- **M3 — Editor + professional UI:** complete; see `validation-editor-m3.md` and
  `validation-editor-ui-visual.md`.
- **M4 — Content & Gameplay Foundation:** active. M4.1–M4.7 and M4-VS1 are implemented; M4.8
  Packaged Sandbox is next. Implement the specified slices in order; do not substitute empty
  subsystem scaffolding.
- **M5 — AI-Native Development System:** after M4; not started. It operates on the engine primitives
  established by M4.
- **M6 — Multiplayer Vertical Slice:** dedicated server, authoritative combat, replication,
  interpolation/prediction and latency/loss/disconnect tests.
- **M7 — Production Rendering & Content:** measured visual quality, performance, and content scale.
- **M8 — Production / Competitive Readiness:** deployment, operations, accessibility, validation,
  and release criteria. See the specification for full deliverables and exit criteria.
- Inventory core (`engine/gameplay/inventory.*`, test `gameplay.inventory`): stacks, drop, weapon
  cycling/bucket selection and holster/equip timing. `.fpsitem` assets, pickups, input bindings and
  animation hooks are not implemented yet.
