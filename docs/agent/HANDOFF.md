# Agent handoff — 2026-10-14

Start here if you are a new agent (OpenCode, ChatGPT/Codex, Claude). Then read `AGENTS.md`,
`SPECIFICATION.md` (authoritative) and the top of `docs/agent/status.md`. File extensions and
their Unreal equivalents: `docs/architecture/file-formats.md`.

## Ground rules (from the project owner)

- Work only in this `game-engine` checkout. Temporary git worktrees are fine for parallel work but
  must be merged and removed afterwards. Do not modify `.claude/`.
- Never push without the owner's approval. Commits must NOT carry AI co-author trailers.
- Quality bar is "Unreal level": data-driven (no hardcoded content/tuning in C++), versioned
  formats with migrations, an ADR in `docs/decisions/` per design decision, tests for every slice.
- Gameplay architecture rule: generic engine systems first, FPS as the first consumer. Keep FPS-only
  player/combat/view-model/recoil code in `gameplay/fps/`.
- Owner reads with ADHD: answer action-first, short lists, one concrete next step.
- Use cheap models / free tiers only; never spend pay-as-you-go credits.

## Quality gate (every slice, all must pass)

```bat
python scripts/check-format.py          :: clang-format 20.1.8 (C:\Users\main\AppData\Roaming\Python\Python314\Scripts on PATH)
scripts\build.cmd windows-debug          :: builds + CTest
scripts\build.cmd windows-release        :: builds + CTest
scripts\build.cmd windows-release --gpu-tests   :: renderer/GPU work
git diff --check
```

Run the format check before the final builds. Latest ADR 0058 gate: Debug **56/56**, Release
**56/56**, Release `--gpu-tests` **58/58**; clang-format 20.1.8, format check and `git diff --check`
pass. Native visual verification is pending.

## Current slice — Death flow, held bot weapons, Deathmatch AI (ADR 0067)

Done on `main`, uncommitted: the bot flicker (root cause: root world transforms were re-decomposed
into other Euler triples; `Scene::worldTransform` now returns a root's own transform and Play writes
whole rotations), the held bot weapon (`.fpschar` v2 socket fields, `gameplay/fps/held-weapon.*`), the
player death flow (`.fpsgamemode` v7, `DeathFlow`, `ui/death-screen.fpsui`, action `respawn` on F /
gamepad North; the field is `respawn-trigger` because `respawn-mode` already means individual|wave) and
the Deathmatch bot tree (`ai/bot-deathmatch.fpsbt`, `.fpsbt` v2). Tools for the next agent: editor
Play logs `subsystem=bot event=state` with `x`, `z` and the active BT branch about twice a second;
`FPS_ENGINE_TEST_PLAY_LOOK=<counts>` turns the player. Known limits: bots do not fight each other; the
sandbox shares the code and compiles but was not run automatically.

## Current slice — Generic weapons, damage and projectiles (ADR 0064)

Implemented in this `feat/weapons-inventory` worktree. Gameplay stays on the `.fpsobj`
`WeaponComponent` (per ADR 0052), which is now `.fpsobj` **v10**; `.fpsweapon` is unchanged. New
`.fpsammo`/`.fpsprojectile` assets are authored through the generic gameplay-asset windows.
`engine/gameplay/damage.*` and `engine/gameplay/projectiles.*` are the generic runtime core, and
`gameplay/fps/combat.*` consumes the extended weapon state machine. Existing scenes/assets/tests
load unchanged (v9 migrates, new fields are behavior-preserving defaults).

Deferred (not placeholders — documented follow-up): inventory slots/pickups/drops, weapon switching
input (number keys/wheel/gamepad), equip/holster animation hooks, `.fpsitem`, `.fpsweapon` ADS
presentation fields, grenade cook/arc preview, health components and `.fpsgraph` damage events, and
HUD crosshair-spread/weapon-name bindings.

## Current slice — Post Process Volumes (ADR 0058)

The implementation is in this `main` checkout: `.fpsobj` v9, scene v21 and project settings v3.
Legacy World Settings grades migrate to one Unbound volume per level; FXAA moves to Project Settings
> Rendering, where the user-selectable methods are None and FXAA. The resolver orders Unbound first,
then Box volumes by priority and stable actor ID, and applies override-aware blends against the active
camera. Create, Details, icons, bounds, scale-gizmo use and Map Check warning are integrated.

The full Debug, Release, Release `--gpu-tests`, clang-format 20.1.8, format-check and diff gates pass.
Native editor visual verification remains pending. The stale sibling `../game-engine-ppv` worktree
was not reused.

## Discoverability follow-up (2026-10-14)

- **Settings > Project Settings…** opens the project's existing `assets/project.fpssettings` through
  the generic gameplay-asset editor via the shared `requestedDataEdit` path (no duplicate files);
  when the asset is missing the command opens Content and reports the Create > Project Settings hint.
  Content's per-asset Details also gained an **Edit Project Settings** button, and Create >
  Project Settings keeps its create-only behavior.
- Project open now applies Project Settings (shadow budget and anti-aliasing) using the **newly
  loaded scene**, so a pre-v21 level's legacy FXAA flag migrates correctly
  (`effectiveProjectAntiAliasingMethod` in `engine/scene/gameplay-assets.*`).
- **Tools > Behavior Tree Debugger (Starter Bot)** opens the running bot's tree during Play. The
  runner's debug state now carries its source asset path; the panel prints the live bot entity and
  the actual tree path and only highlights active nodes when the open tree matches the running tree.
- Combo popups opened from a separate asset-editor window are now non-focusable
  (`NoFocusOnAppearing | NoFocusOnClick` in `editor-style.hpp`; the viewport backend maps
  `NoFocusOnClick` to `SDL_SetWindowFocusable(false)`), so opening/hovering a dropdown no longer
  flickers the editor window's focus.
- Native visual verification (create/open the dropdowns, Play the debugger, toggle AA) is still
  pending; automated coverage is in `editor.architecture`, `editor.ai`, `gameplay.ai`,
  `gameplay.content-assets`.

## How to run

- Editor: `build\windows-release\fps_editor.exe` (auto-opens `starter-project/starter.fpsproj`).
- Sandbox game: `build\windows-release\fps_sandbox.exe`, press Space.
- Use **Release** for playtesting: ~155–175 FPS at 1920×1037 on the owner's RTX 5070. Debug runs
  ~45 FPS by design (unoptimised editor + Vulkan validation); hot modules are already optimised in
  Debug via `FPS_OPTIMIZE_HOT_DEBUG`.
- Diagnostics env vars: `FPS_ENGINE_PROFILE=1` (frame CPU split, GPU pass times and sun cascade
  stats every 2 s on stderr; the sandbox prints the GPU/shadow part too),
  `FPS_ENGINE_PROFILE_ORBIT=<rad/s>` (editor flies the viewport camera in a circle),
  `FPS_ENGINE_VIDEO_SETTINGS=<file>` (use this `user.fpsvideo`), `FPS_ENGINE_VIDEO_CVARS="sg.ShadowQuality
  0;r.ScreenPercentage 50"` (console variables for this run, editor and sandbox),
  `FPS_ENGINE_TEST_AUTOPLAY=1` (editor starts Play), `FPS_ENGINE_VULKAN_VALIDATION=1` (validation in
  Release), `FPS_ENGINE_TEST_PROJECT` / `FPS_ENGINE_TEST_SCENE` (skip starter auto-open).
- Editor console: `help` lists everything, including the Unreal-named video variables `r.VSync`,
  `r.ScreenPercentage`, `t.MaxFPS`, `r.FullScreenMode`, `fov`, `scalability`, `sg.*Quality`
  (VSync is off by default, as in Unreal). Settings > Engine Scalability, the viewport
  "Scalability" dropdown and Settings > Video Settings... edit the same `user.fpsvideo`; the sandbox
  opens an in-game menu with Esc.

## Pending verification — Post Process Volumes (ADR 0058)

Launch `fps_editor.exe`; use Create > Volume > Post Process Volume. Confirm its icon is selectable,
Box bounds draw in the viewport, the scale gizmo changes those bounds, and each Details override
checkbox can be toggled and saved/reloaded. Play and move the active camera through the blend radius.
Create two enabled Unbound volumes at the same priority and confirm Build > Map Check warns. Open
Project Settings and verify Rendering > Anti-Aliasing Method (`None` / `FXAA`); change it and
`sg.AntiAliasingQuality` and verify the composite filter responds.

## Editor UI direction (2026-10-11)

The owner backed out the "Studio" redesign (ADR 0061, reverted in `a013d3c`; history stays in git)
and kept the old editor look. ADR 0062 keeps three pieces of it: the Lucide icon subset (ISC) used
across toolbars, Outliner and Content; the viewport navigation overlay (view label, XYZ gizmo with
snap/orbit, Zoom/Pan/Camera/Projection buttons, numpad views); and a real orthographic projection
(`core::Camera::orthographic`, renderer, picking). Do not reintroduce the Studio palette,
workspace tabs, area headers, Details tab strip or Studio dropdowns. Manual check pending: launch
`build\windows-release\fps_editor.exe`, click gizmo axes (view switches to Top/Front/... Orthographic,
second click flips side), drag the gizmo, use Zoom/Pan, add a Player Start and toggle Camera.
`FPS_ENGINE_TEST_VIEW=top` (or front/right/ortho/camera...) applies a view on start-up.

## What exists now (showcase work, 2026-10-06 → 10-08)

| Area | State | ADR |
|---|---|---|
| Physics: body write-back, mass/damping/gravity, world air/gravity, initial velocity | done | 0036, 0038, 0039 |
| Built-in shapes, placement (Solid in Editor, drop to surface, surface snap) | done | 0040, 0041 |
| Multi-select with shared Details, Alt+click reset, Blender-style wrap drag | done | 0042 |
| Blueprint editor as window or split | done | 0037 |
| Asset editors (Blueprint, UI Designer, gameplay/data/tag editors) as genuine OS windows: ImGui docking + multi-viewports, platform secondary windows, UI-only secondary swapchains, host modes Separate/Docked/Beside Viewport with persisted per-asset rects | done; needs human check of multi-monitor/DPI | 0060 |
| Sun shadows, sky gradient, hemispheric ambient, FXAA | done | 0043 |
| Starter arena level, Poly Haven CC0 props, world-space grid UVs | done | 0044 |
| First-person mannequin + M4 rifle, two-hand IK, procedural sway/recoil/reload | done | 0045 |
| Hitscan feedback: tracers, flash, sparks, decals, impulses, CC0 weapon audio | done | 0046 |
| Destructible objects (Glass/Wood/Concrete/Metal presets) | done | 0047 |
| VSync toggle (`r.VSync`), frame profiler, Debug hot-module optimisation | done | — |
| Data-driven content: Physical Materials (`.fpsphysmat`), effects (`.fpsfx`), sound cues (`.fpscue`), destruction presets (`.fpsdestruct`), project settings; BF-style destruction (damage types, stages, cell holes, structural collapse, explosives); schema-driven asset editors; `.fpsobj` v3, scene v14 | done | 0048 |
| Blueprint instance Collider overrides (per-field, reset to Blueprint, multi-edit), Edit Blueprint from Details, Play banner in Blueprint editor; scene v15 | done | 0049 |
| Lights: Directional (drives the sun) / Point / Spot components (64 forward lights, inverse-square + spot cones), effect lights on muzzle flash and explosions, Sound Emitter actors, editor viewport icons + helpers, Create > Light / Audio; scene v16, `.fpsobj` v4, `.fpsfx` v2 | done (branch `feat/lights-and-viewport-icons`) | 0050 |
| Character (`.fpschar`) and Weapon (`.fpsweapon`) assets: mesh/texture, clip and joint names, IK hints, first-person camera and hold pose, sockets (incl. ejection port), sway/bob/landing/sprint, recoil spring and reload keyframes all data; project settings `default-character` / `default-weapon`; shipped `assets/characters/mannequin.fpschar`, `assets/weapons/m4.fpsweapon`; editor Create/forms with Alt+click reset (issue #94) | done (branch `worktree-agent-a2435a7acd94bffba`) | 0052 |
| Point/Spot shadows (spot map, 6-face point cube in a depth array, PCF, Shadow Bias/Slope Bias, project budget `max-shadowed-lights`/`shadow-resolution`/`shadow-layers`, per-layer cache), clustered forward lighting (16x9x24 froxels, 256 lights), Sky Light (replaces World Settings ambient), up to 4 directional lights + Atmosphere Sun mark, lighting warnings (Details, Output Log, Build > Map Check), depth-aware viewport icons; scene v17, `.fpsobj` v5 | done (branch `worktree-agent-a0de49e2797e95c01`) | 0051 |
| Cascaded sun shadows (1-4 cascades, practical splits, texel-snapped sphere fits, 10 % slack reuse, static/dynamic caster cache, per-light Dynamic Shadow Distance/Num Cascades/Distribution Exponent/Transition Fraction), Engine Scalability (Low..Cinematic + 8 `sg.*Quality` groups), `user.fpsvideo` (resolution scale, `t.MaxFPS`, VSync, window mode, FOV), editor Settings menu + toolbar dropdown + Video Settings panel, sandbox Esc menu, GPU pass timings; scene v18, `.fpsobj` v6, `shadow.vert` removed | done (branch `worktree-agent-a3f877d78efe7b133`) | 0053 |
| Runtime UI framework: `.fpsui` Widget Blueprints (Canvas Panel, boxes, Overlay, Border, Size Box, Spacer, Text, Image, Button, Slider, Check Box, Combo Box, Progress Bar), measure/arrange layout with DPI scale, hover/press/focus, keyboard + gamepad navigation, input modes, bindings and `{Variable}` text, widget events into `.fpsgraph` (graph v2: call arguments/results/event payloads), UI/settings script nodes, Inter TTF via stb_truetype, `ui` input context, Pause as data (game-mode graph), pause menu + HUD as widgets (hardcoded Esc menu removed), UI Designer in the editor (palette, hierarchy, canvas preview, Details, Graph tab, undo through EditorTransactions); `docs/architecture/ui.md` | done (branch `worktree-agent-abc3d7fc9c0561fed`) | 0055 |
| Script arrays and ForEach: `Array` value and pin type, Array.* natives, ForEach op with Body/Completed, `.fpsgraph` v3; editor palette entries not yet | Proposed - needs human review | ADR 0066 |
| UI Designer v2 parts 14-15: List View and Tile View bound to a script array (virtualized rows from an entry User Widget, `OnSelectionChanged`); ForEach Body and Completed branches in the Graph tab; array literal item editing; hot reload of a saved `.fpsui` in a running Play; alignment guides in the designer; `.fpsui` v6 | Proposed - needs human review | ADR 0063 |
| UI Designer v2 part 12: User Widgets (place a .fpsui inside another; exposed properties as instance overrides; cycle, missing-asset and override diagnostics; `.fpsui` v5); List View / Tile View and designer UX not started | Proposed - needs human review | ADR 0063 |
| UI Designer v2 part 11: widget animations (opacity, translation, scale, angle, tint, visibility tracks with easings; `.fpsui` v4); Play, Reverse, Stop and AnimationFinished; designer Animation timeline with keys, scrub and playback | Proposed - needs human review | ADR 0063 |
| UI Designer v2 part 10: `.fpsuistyle` editor in its own asset window (optional fields, state colours, live preview over the project default style); Text widgets take a style for colour and font size | Proposed - needs human review | ADR 0063 |
| UI Designer v2 part 6: Rich Text widget (`<b>`, `<i>`, `<color=#hex>` markup; bold and italic drawn after font family assets) | Proposed - needs human review | ADR 0063 |
| UI Designer v2 parts 2-3: Scroll Box (wheel in editor and sandbox, thumb drag, focus scrolling, clipped content), Uniform Grid and Grid panels; Wrap Box, Widget Switcher, Named Slot and Throbber added; Editable Text / Editable Text Box (UTF-8 model, editor text entry, OnTextChanged/OnTextCommitted; sandbox text input via window events; manual check pending); Rich Text not started | done for these; Proposed | 0063 |
| UI Designer v2 part 1: per-widget render transform (translation, scale, shear, angle, pivot) and Clip To Bounds (triangle clipping, hit clipping); `.fpsui` v3 with migrations; designer preview does not show transforms or clipping yet | done, Proposed - needs human review (Debug/Release 56/56, gpu tests not run) | 0063 |
| Issue #15 genre-agnostic framework: Pawn/Character composition, Player/AI Controller possession, GameMode/GameState/PlayerState, PlayerStart spawn/respawn, Camera Manager (first/third/top-down/orbit), data-driven CharacterMovement, `.fpsgamemode`/`.fpsmove`, `.fpsobj` v8, scene v20, settings v2, editor Create/Details/World Settings, gameplay script natives, FPS template and Third-Person proof level | implemented; Debug 50/50, Release 50/50, GPU 52/52; native play/visual review pending | 0057 |
| Generic AI (issue #78): `engine/ai/` Blackboard (`.fpsbb` v1), Behavior Tree (`.fpsbt` v1) and Perception; deterministic runner with composites/decorators/services/tasks and aborts; `AIController` runs the GameMode's default tree; `.fpsgamemode` v2 AI fields; shipped `assets/ai/bot.fpsbb` + `ai/bot-combat.fpsbt`; the FPS starter bot now runs them through the runner + perception (M4.7 hard-coded state machine removed); Behavior Tree + Blackboard ImGui editors with live Play debug; typed Set/Get blackboard script nodes | implemented; Debug 52/52, Release 52/52, GPU 54/54; no visual check | 0059 |
| Post Process Volumes and project Anti-Aliasing Method (`.fpsobj` v9, scene v21, project settings v3), legacy migration, runtime blending and editor authoring | implemented; full gate and native visual verification pending | 0058 |
| Generic weapons, damage and projectiles: `.fpsammo`/`.fpsprojectile` assets, generic point/radial `DamageSystem`, pooled ray-swept `ProjectileSystem`, `.fpsobj` v10 WeaponComponent fire modes/RPM/ammo/projectile/reload modes/spread/recoil and the upgraded `Combat` state machine | implemented; Debug/Release/GPU gates and native editor visual review pending | 0064 |
| Weapons part 3 (ADR 0064): merge with main (ADR 0065) done; projectile pool wired into Player with grenade cook/release/throw and arc preview; `.fpsdamage` damage type table (target and player multipliers) applied to hitscan, projectile and radial damage; graph events `OnDamaged`/`OnDefeated` per entity; `.fpsobj` v11 equip/holster/throw sounds and projectile impact cues routed through `WeaponFeedback`; project settings v4 `loadout-item` default loadout replacing `starterWeaponItems`, v5 `damage-table`; generic `PickupSystem` with Player drop/collect/auto-raise; `PlayerFrame` switch phase and seconds-left hooks. Not done: rendering of projectiles, the throw arc and pickups in sandbox/editor, a drop input binding, authored pickup placement in scenes, shipped equip/holster/throw cue assets, graph editor palette entries for `OnDamaged`/`OnDefeated`. | implemented; Debug 59/59, Release 59/59; visual and audio checks pending | 0064 |
| Weapon switching and inventory (ADR 0064 part 2): `engine/gameplay/inventory.*` slots, stacks, drop, weapon buckets 1-9, cycling and holster/equip timing; `.fpsitem` v1 assets (editor Create/Details, Content Drawer, `item://`); mouse-wheel and number-row (1-9) and D-pad bindings in `input-actions.fpsinput`; Player loadouts with per-weapon magazine/reserve retained across switches; HUD variables `Weapon.Name` and `Crosshair.Spread` (default HUD shows the weapon name). Not done: pickup actors, equip/holster animation hooks, per-weapon feedback audio, grenades/throwables (cook, arc), graph damage types/health events | implemented (Debug 58/58, Release 58/58, GPU 60/60); native Play switching, HUD and editor visual checks pending | 0064 |
| Generic match rules (`.fpsgamemode` v5): teams and friendly fire, PlayerState/GameState scoring, MatchFlow (warmup, rounds, time and score limits, last-team-standing), team PlayerStart tags (scene v22), wave respawn and spawn protection, match events for the game-mode graph, shipped Deathmatch / Team Deathmatch / Elimination templates, scoreboard + kill feed + round clock HUD. Sandbox and editor Play; `bot-slots` AI opponents (BotSquad) that shoot the player, player damage and spawn protection; editor authoring of teams, respawn and spawn teams. Not done: bot-versus-bot, per-bot respawn in a round | implemented; visual checks and review pending | 0065 |

Historical status snapshot (2026-10-10): issue #15 implementation beyond the ADR 0056 ownership foundation. The FPS
starter consumes the shared movement component and GameMode/Pawn assets; World Settings can select
the shipped Third-Person mode in `scenes/third-person-test.fps`. Debug **50/50**, Release **50/50**,
and Release `--gpu-tests` **52/52** pass. `clang-format 20.1.8`, `python scripts/check-format.py`,
`git diff --check`, and Release asset validation (**239 assets, 0 issues**) pass.
**Pending human verification:** launch the FPS starter; open the
Third-Person test scene in `fps_editor`, Play, inspect the mannequin and spring-arm collision, walk/
jump, then Stop and verify the authored scene is unchanged. Also confirm FPS movement/look/fire/reload
still match the established sandbox behavior. No GUI or visual check is claimed yet.

Destruction/content limits (ADR 0048): no recorded explosion sound (pitched CC0 clips); cell walls
must be boxes; bot physics/nav ignore runtime destruction; explosions don't damage player/targets;
asset editors have no live preview.

## Known issues / next priorities

1. **Art quality:** CC0 art is the ceiling; the owner plans to buy pro packs (arms, guns, character,
   sounds). Check licence and format before import.
2. **Renderer gaps vs Unreal:** no GPU skinning, no true additive blending/decal materials, no SSR/GI,
   reflections are sky-only, local shadows are opaque-only and CPU-clustered (ADR 0051), no TAA/TSR,
   and only the primary directional light has cascades. Post-process bloom/DOF/motion blur/LUT remain
   future work under ADR 0058.
3. **Destruction limits:** box fragments (not mesh slices); bot physics/nav do not see breaks; F
   restart keeps things broken (Stop restores).
4. **Collision channel responses** (Block/Overlap/Ignore UI) are stored but not enforced body-vs-body.
5. `tests\integration\editor-visual-test.ps1 -ExerciseStarterProject` clicks an old Play-button
   position (toolbar Play is now centred) — fix the script.
6. Bot is a green box; bot shots have no tracers/sounds.
7. Time-of-day sun (Unreal SunSky-style) requested as a future feature.

Open GitHub issues track the long-term roadmap; showcase follow-ups: #94 (character/weapon assets, done by ADR 0052), #95 (collision channels), #96 (visual-test script), #97 (renderer gaps), #98 (destruction follow-ups), #99 (time of day).
