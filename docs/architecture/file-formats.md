# File formats

Every authored engine file is versioned UTF-8 text (diffable, mergeable and editable by agents).
Unlike Unreal, where nearly everything is a binary `.uasset` and the type lives inside the file, each
asset type here has its own extension. Format details and migrations live in the linked ADRs and in
`serialization.md`.

## Engine files and their Unreal equivalents

| Extension | What it is | Unreal equivalent | Reference |
|---|---|---|---|
| `.fpsproj` | Project file | `.uproject` | `resources.md` |
| `.fps` | Scene / level | `.umap` | ADRs 0038, 0049, 0050, 0051, 0053, 0054, 0057, 0058 (scene v21: Post Process Volume actor and migrated World Settings grade) |
| `.fpsobj` | Game Object Blueprint (incl. Light, Character, Camera, Movement and Post Process Volume components) | Blueprint `.uasset` | ADRs 0037, 0048, 0050, 0051, 0053, 0054, 0057, 0058, 0064 (v10: extended WeaponComponent fire modes, ammo/projectile, reload, spread/recoil) |
| `.fpsgraph` | Visual script graph (v3: array type and ForEach, ADR 0066; v2 adds call arguments, result variables, event payloads; v1 and v2 migrate) | Blueprint graph (inside `.uasset`) | `visual-scripting.md`, ADRs 0030, 0055 |
| `.fpsui` | Widget Blueprint: widget tree, bindings, the graph that handles its events | Widget Blueprint (UMG) `.uasset` | `ui.md`, ADR 0055 (v1), ADR 0063 (v3; v6 adds List View and Tile View fields) |
| `.fpsphysmat` | Physical Material | Physical Material `.uasset` | ADRs 0048, 0056 (runtime owner moved to `engine/gameplay/`) |
| `.fpsmat` | Render material / material instance (`parent` + overridden fields only): base colour, normal, ORM, emissive, opacity, blend mode, two-sided, UV mode | Material / Material Instance `.uasset` | ADR 0054 (v1) |
| `.fpsfx` | Effect (emitter list, optional transient light) | Niagara System `.uasset` | ADRs 0048, 0050 (v2), 0056 (runtime owner moved to `engine/vfx/`) |
| `.fpscue` | Sound Cue | Sound Cue / MetaSound `.uasset` | ADRs 0048, 0056 (runtime owner moved to `engine/audio/`) |
| `.fpsdestruct` | Destruction preset | Geometry Collection / Chaos settings `.uasset` | ADRs 0047, 0048, 0056 (runtime owner moved to `engine/gameplay/`) |
| `.fpschar` | Character (body mesh, clips, IK joints, first-person camera) | Character Blueprint + Animation Blueprint inputs | ADR 0052 |
| `.fpsweapon` | Weapon presentation (mesh, sockets, hold pose, sway, recoil, reload choreography) | Weapon Data Asset | ADR 0052 |
| `.fpsammo` | Ammunition type (name, reserve stack, damage multiplier, penetration depth) | Ammo Data Asset | ADR 0064 (v1) |
| `.fpsprojectile` | Simulated projectile (ballistics, bounces, penetration, fuse, direct/radial damage, impact effect/sound) | Projectile Data Asset | ADR 0064 (v1) |
| `.fpsitem` | Inventory item (name, max stack, weapon slot 0-9, equip/holster seconds, optional world `.fpsobj`) | Item Data Asset | ADR 0064 (v1) |
| `.fpsdamage` | Damage type multipliers per type: `target` (damage to damageable targets) and `player` (damage the player takes) | Damage Type Table | ADR 0064 (v1) |
| `.fpsgamemode` | Default Pawn Blueprint, Player/AI Controller class, HUD Widget, camera mode and respawn rules | GameMode Blueprint | ADR 0057 (v1) |
| `.fpsmove` | CharacterMovement tuning (walk/fall/fly/swim speeds, acceleration, jump, gravity, air control, step and slope) | CharacterMovement Data Asset | ADR 0057 (v1) |
| `.fpsbb` | AI Blackboard: typed keys (bool, int, float, vector, entity, name) | Blackboard Data Asset | ADR 0059 (v1) |
| `.fpsbt` | AI Behavior Tree: composites, decorators, services and tasks | Behavior Tree `.uasset` | ADR 0059 (v1) |
| `.fpsmesh` | Cooked mesh | Static/Skeletal Mesh `.uasset` | `resources.md` |
| `.fpstable` | Data table | Data Table `.uasset` | `gameplay-data.md`, ADR 0025 |
| `.fptags` | Gameplay tag list | `Config/DefaultGameplayTags.ini` | `gameplay-data.md` |
| `.fpsinput` | Input actions and contexts (`gameplay`, and `ui` for menu navigation) | Input Action / Input Mapping Context `.uasset` | issue #16, ADRs 0033, 0055 |
| `.fpsnav` | Baked navigation | NavMesh data stored in the level | `navigation.md` |
| `project.fpssettings` | Project settings (including default GameMode, character/weapon, effect pools, lights and Anti-Aliasing Method) | `Config/Default*.ini` | ADRs 0048, 0050, 0051, 0052, 0057, 0058 (v3; v1/v2 migrate) |
| `user.fpsvideo` | Per-user video settings: scalability levels, resolution scale, frame-rate limit, VSync, window mode, FOV (`user-settings/` for the game, the editor preferences folder for the editor) | `GameUserSettings.ini` | ADR 0053 (v1) |
| `.cfg` (`player.cfg`, `weapon.cfg`) | Legacy sandbox tuning | `.ini` | `runtime.md` |

### `.fpsui` Widget Blueprint (ADR 0055, version 6 per ADR 0063)

`fps-ui 5`, optional `graph "<project-relative .fpsgraph>"`, `design-size <w> <h>` (default
1920 1080), then exactly one root `widget <Type>` ... `endwidget` block; children nest inside their
parent's block. Types: `CanvasPanel VerticalBox HorizontalBox Overlay Border SizeBox Spacer Text
Image Button Slider CheckBox ComboBox ProgressBar ScrollBox UniformGrid Grid WrapBox UserWidget
WidgetSwitcher Throbber NamedSlot EditableText EditableTextBox RichText`. Rich Text uses `text`
(inline markup: `<b>`, `<i>`, `<color=#RGB|#RRGGBB|#RRGGBBAA>` and their close tags; `\<` is a
literal `<`), `font-size`, `color`, `justification`, `wrap`, `wrap-width`. Editable Text adds `text`,
`max-length`, `hint-text`, `font-size`, `color`, `size`; the box also `brush-color`, `corner-radius`, `padding`. Wrap Box adds `horizontal-spacing` and `vertical-spacing`; Widget
Switcher `active-index`; Throbber `pieces`, `speed` and `color`. Uniform Grid
adds `columns`; children of a Uniform Grid or Grid take `row`, `column`, and Grid children also
`row-span` and `column-span`. Inside a block each line is `key value`
(numbers, `0`/`1` bools, quoted strings, enum names, space-separated vectors); only fields that
differ from the type's defaults are written, `name "<Unique_Name>"` always. Repeated keys: `option
"<text>"` (Combo Box) and `bind "<property>=<Variable>"` (properties: `visibility percent value
checked selected enabled opacity`; `opacity` drives the render opacity 0..1). Unknown keys for the widget type, duplicate keys or names, leaf
widgets with children, more than 1024 widgets or depth 32, bad references and out-of-range values
are rejected with a line number. Slot fields (`anchors`, `offsets`, `alignment`, `z-order`,
`auto-size`, `slot-padding`, `h-align`, `v-align`, `fill`, `fill-weight`) describe how a widget sits
in its parent. Version 3 adds, to every widget, `clip-to-bounds` (0/1: children clip to its
rectangle when drawn and hit tested) and the render transform: `render-translation <x> <y>`
(layout units), `render-scale <x> <y>` (default 1 1), `render-shear <x> <y>` (default 0 0),
`render-angle <degrees>` (clockwise), `render-pivot <x> <y>` (0..1 of the rectangle, default 0.5
0.5). Scroll Box adds `vertical 0|1`, `scroll-step`, `scrollbar-thickness`, `scrollbar-color` and
`scrollbar-track-color`; its scroll offset is runtime state and is not written. Migrations: v1 and v2 files load unchanged (every new field defaults to off or identity)
and are written as v3 on the next save. `project.fpssettings` (still version 1, additive) gains `default-font` (`.ttf`) and
`game-mode-graph` (`.fpsgraph`). `.fpsgraph` **v2** adds, per node line, an argument list
(`lit <type> "<value>"`, `var "<name>"`, `event <index>`) and a result variable name (v1 files get
`0 ""` appended on load).

### UI style `.fpsuistyle` (ADR 0063, part 8)

`fps-ui-style 1`, then optional `name "<text>"`, `font-size <1..256>`, `padding l t r b` (0..1024),
`corner-radius <0..256>`, `border-width <0..64>`, and `state normal|hovered|pressed|disabled` with
any of `background`, `foreground`, `border` (`#RGB`, `#RRGGBB`, `#RRGGBBAA`) and `image "<path>"`
(project-relative, no `..`). `#` starts a comment only when followed by a space. Widgets do not
reference a style yet (ADR 0063, part 8 limits).

### Font family `.fpsfont` (ADR 0063, part 7)

`fps-font 1`, then `regular "<file>"` (required) and optional `bold`, `italic`, `bold-italic`. Paths
are relative to the family file. `#` starts a comment. Unknown versions, keys and unquoted values
are rejected with the line number. No migration yet (version 1 is the first). Used as
`default-font` in `project.fpssettings`.

### Character and weapon assets (ADR 0052)

- `.fpschar` (`fps-character 1`) and `.fpsweapon` (`fps-weapon 1`) are `key value` text like the other
  ADR 0048 assets (numbers, quoted strings, three-component vectors, enum names). `.fpschar` repeats
  `hidden-joint "name"` for the first-person hide list; `.fpsweapon` nests `keyframe` ...
  `endkeyframe` blocks (`time`, `target` handguard|magazine|pouch, `tilt`) for the reload.
- Files omitting a field keep the engine default (equal to the shipped `mannequin.fpschar` /
  `m4.fpsweapon`); the hidden-joint list and reload keyframes are taken from the file as written.
- `project.fpssettings` (still version 1, additive): `default-character`, `default-weapon`.
- `.fpschar` is **`fps-character 2`** (ADR 0067): `held-weapon "<.fpsweapon>"` (empty = the project's
  default weapon), `weapon-socket "<joint>"` (default `DEF-hand.R`), `weapon-socket-mode aim|joint`,
  `weapon-socket-offset x y z` (weapon axes, metres) and `weapon-socket-rotation x y z` (degrees). A
  non-player body (a bot) holds that weapon on that joint. v1 migrates in memory with the defaults.

### Light versions (ADRs 0050, 0051)

- `.fpsobj` v4 added the `light` component; **v5** adds `shadow-bias`, `shadow-slope-bias`,
  `atmosphere-sun`, `sky-source`, `lower-color` and type `sky` (3). Older files load unchanged
  (omitted fields keep defaults).
- Scene v16 added the per-entity `light` / `audio` records; **v17** appends `<shadow-bias>
  <shadow-slope-bias> <atmosphere-sun> <sky-source> <lower-r> <lower-g> <lower-b>` to a present
  `light` record (v16 migrates with `0.5 0.5 0 0 0.07 0.065 0.055`).
- `project.fpssettings` (still version 1, additive): `max-shadowed-lights`, `shadow-resolution`,
  `shadow-layers`.

### Cascaded sun shadows (ADR 0053)

- `.fpsobj` **v6** adds the light fields `dynamic-shadow-distance` (1..2000 m, default 80),
  `num-cascades` (1..4, default 3), `cascade-distribution-exponent` (1..4, default 3) and
  `cascade-transition-fraction` (0..0.5, default 0.1); they apply to the primary Directional Light.
  v5 files load unchanged (omitted fields keep the defaults).
- Scene **v18** appends `<dynamic-shadow-distance> <num-cascades> <cascade-distribution-exponent>
  <cascade-transition-fraction>` to a present `light` record (v17 migrates with `80 3 3 0.1`).

### `user.fpsvideo` (ADR 0053)

`fps-video-settings 1` then one `key value` per line, all required: `view-distance`,
`anti-aliasing`, `post-processing`, `shadows`, `reflections`, `effects`, `textures`,
`global-illumination` (quality level 0..4 = Low, Medium, High, Epic, Cinematic),
`resolution-scale` (25..200 percent), `max-fps` (0 = unlimited, else 10..1000), `vsync` (0/1),
`window-mode` (`windowed`, `borderless`, `fullscreen`) and `field-of-view` (horizontal degrees,
60..120). Unknown keys, duplicates, missing keys, malformed or out-of-range values and unknown
versions are rejected; the game and editor then use the defaults (High, 100 percent, unlimited,
VSync off, windowed, FOV 90) and log the reason. Saved atomically.

### Gameplay runtime ownership (ADR 0056)

ADR 0056 moves existing gameplay asset loaders and consumers into engine gameplay, VFX, audio,
physics, and animation modules. It changes no authored format or version: `.fpsphysmat`, `.fpsfx`,
`.fpscue`, and `.fpsdestruct` retain their signatures and ResourceManager loading behavior.

### Gameplay framework (ADR 0057)

- `.fpsgamemode` (`fps-game-mode 1`) declares a display name, required project-relative default
  `.fpsobj`, default controller (`player` or `ai`), optional `.fpsui` HUD, camera mode
  (`first-person`, `third-person`, `top-down`, `orbit`), and respawn enable/delay/maximum count.
- `.fpsmove` (`fps-movement 1`) declares finite walk/sprint speed, acceleration/deceleration,
  jump speed, gravity, air control, step height, maximum slope, fly speed and swim speed.
- `.fpsobj` **v8** adds typed `character`, `camera` and `movement` component blocks; v7 files migrate
  unchanged. Pawn compositions may also use the existing typed `mesh`, `animation` and `weapon`
  components.
- Scene **v20** adds `world-game-mode "<.fpsgamemode path>"` and a `player-start 0|1` field in
  every entity block. v19 adds default non-PlayerStart markers on migration. The World Settings
  override may be empty to use the project default.
- `project.fpssettings` **v2** adds `default-game-mode`; v1 migrates with an empty default to retain
  legacy behavior.

### Match rules, teams and respawn (ADR 0065)

- `.fpsgamemode` is **v5**. v3 adds `kill-score` and repeated `team "<name>" r g b a <max players>
  <friendly fire 0|1>` records (at most 8, unique names; empty = free-for-all). v4 adds
  `warmup-seconds`, `round-count`, `round-seconds`, `round-end-seconds`, `score-limit` and
  `win-condition` (`most-score` or `last-team-standing`). v5 adds `respawn-mode`
  (`individual` or `wave`), `respawn-wave-seconds` and `spawn-protection-seconds`. v6 adds `bot-slots` (0..8 AI opponents).
  v1-v5 migrate in
  memory with defaults.
- `.fpsgamemode` is **v7** (ADR 0067), the death flow: `respawn-trigger auto|manual`,
  `death-screen-widget "<.fpsui>"` (empty = no screen), `death-fade-seconds`,
  `death-camera still|orbit-killer`, `death-camera-distance`, `death-camera-orbit-speed`. v1-v6
  migrate in memory with `auto`, no screen, a 1 s fade and a still camera. (`respawn-mode
  individual|wave` is unchanged and still means when a team respawns; `respawn-trigger` means who
  asks for it.)
- `ui/death-screen.fpsui` is a normal `fps-ui` file. It binds to runtime globals `Death.Layer`
  (visibility name), `Death.Fade`, `Death.KilledBy`, `Death.Seconds`, `Death.Countdown`,
  `Death.Manual`, `Death.Prompt` and `Death.Waiting`.
- `.fpsinput`: the `respawn` action (default `keyboard f`, `gamepad-button north`) belongs to the
  `gameplay` context; it is a separate action, so it may share F with `reset`.
- Scene **v22** stores `player-start <0|1> <team>` per entity, where team is -1 (any team) or a
  GameMode team index 0-7. v21 migrates in memory with -1.
- `ui/match-hud.fpsui` is a normal `fps-ui 1` file. Its match widgets bind to runtime globals
  `Match.*`, `Team.<n>.*` and `KillFeed.<n>`.

### AI blackboard and behavior tree (ADR 0059)

- `.fpsbb` (`fps-blackboard 1`) declares a `name` and repeated `key <type> "<name>"` records with
  types `bool`, `int`, `float`, `vector`, `entity` and `name`. Duplicate keys, empty names, unknown
  types and unknown versions are rejected.
- `.fpsbt` (`fps-behavior-tree 2`, v1 files migrate unchanged; ADR 0067) declares a `name` and one `node <Type> "<name>"` root. Child
  nodes are `node`, attached decorators are `decorator`, attached services are `service`; every block
  closes with `endnode`. Properties are `key value` lines (`key`, `source-key`, `result-key`,
  `comparison`, `bool-value`, `int-value`, `float-value`, `vector-value`, `name-value`,
  `entity-value`, `cooldown`, `time-limit`, `tick-interval`, `acceptance-radius`, `wait-seconds`,
  `loop-count`, `abort`, `finish-mode`, `result`, `graph`, `animation`). Unknown types/properties,
  malformed nesting and out-of-range values are rejected with a line number.
- `.fpsbt` v2 adds the node types `FindRandomLocation` (`key`, `min-distance`, `max-distance`),
  `FindCoverLocation` (`key`, `source-key` = threat, `search-radius`), `FindStrafeLocation` (`key` =
  target, `result-key`, optional `source-key` = float key holding the preferred range,
  `strafe-step`, `keep-distance`) and `ReloadWeapon`; the property `memory 1` on a `Sequence` (it
  resumes at the child that was running) and `repath-distance` on `MoveTo`. Shipped:
  `ai/bot-deathmatch.fpsbt` with `ai/bot-deathmatch.fpsbb`.
- `.fpsgamemode` **v2** adds `default-behavior-tree` (`.fpsbt`) and `default-blackboard` (`.fpsbb`);
  v1 migrates in memory with empty values (an AI controller without a tree does nothing).

### Post Process Volumes and project anti-aliasing (ADR 0058)

- `.fpsobj` **v9** adds the generic `post-process-volume` component. Fields are `mode` (`box` or
  `unbound`), `enabled`, signed `priority`, `blend-radius`, `blend-weight`, active override bitmask,
  `exposure`, `tonemapper` (`none`, `reinhard`, `aces-fitted`), `contrast`, `saturation` and
  `vignette`. v8 files migrate unchanged. Override bits 5–8 are reserved for bloom, depth of field,
  motion blur and a LUT; these future slots currently have no serialized values and are rejected if
  set.
- Scene **v21** appends `post-process-volume 0` or a present record to each entity. The record stores
  mode, enabled, priority, blend radius/weight, override mask and the five implemented values. v20
  adds empty records during migration. Older versions migrate sequentially. A legacy `world-post`
  record becomes one enabled Unbound volume per level with all five current fields overridden; old
  defaults are used if the record was absent. New scene saves omit `world-post` entirely.
- A pre-v21 scene with an old trailing FXAA flag carries `legacy-aa-migration 0|1` only as a temporary
  cross-document migration hint. It is not an editable scene setting; after Project Settings v3 is
  explicitly saved, the hint is inactive and is removed from disk on the next scene save.
- `project.fpssettings` **v3** adds `anti-aliasing-method none|fxaa` (default `fxaa`) in the Rendering
  category. v1/v2 add the FXAA default in memory. TAA and TSR enum IDs are reserved and rejected until
  implemented. `sg.AntiAliasingQuality` remains in `user.fpsvideo`; Low disables FXAA, while higher
  levels allow the project method to take effect. Project `none` always disables it.

### Generic ammunition and projectiles (ADR 0064)

- `.fpsitem` (`fps-item 1`) declares `name`, `max-stack` (1..1000), `weapon-slot` (0 = not a weapon,
  1..9 bucket), `equip-seconds`, `holster-seconds` and `world-object` (`.fpsobj`, project-relative,
  optional). Weapon items must name a world object carrying a weapon component; sandbox starter
  loadout items are `items/rifle-a.fpsitem` and `items/rifle-b.fpsitem`.
- `.fpsammo` (`fps-ammo 1`) and `.fpsprojectile` (`fps-projectile 1`) are schema-driven `key value`
  text assets like the other ADR 0048/0052 documents. `.fpsammo` declares `name`, `max-stack`,
  `damage-multiplier` and `penetration-depth`. `.fpsprojectile` declares `name`, `speed`,
  `gravity-scale`, `drag`, `lifetime`, `radius`, `bounces`, `penetration-depth`, `damage`,
  `damage-type` (`bullet`/`high-calibre`/`explosive`/`melee`/`impact`), `radial-radius`,
  `radial-falloff`, `fuse`, `impulse`, `impact-effect` (`.fpsfx`) and `impact-sound` (`.fpscue`).
  Unknown/duplicate fields, out-of-range values and unknown versions are rejected with a line number.
- `.fpsobj` **v10** extends the `weapon` component with `trigger-mode` (`semi`/`burst`/`auto`),
  `burst-count`, `rounds-per-minute` (0 = the legacy `fire-interval`), `ammo-type` (`.fpsammo`),
  `projectile` (`.fpsprojectile`), `reload-cancel`, `tactical-reload-seconds`,
  `empty-reload-seconds`, `spread-base`, `spread-bloom-per-shot`, `spread-recovery`, `recoil-pitch`
  and `recoil-yaw`. v9 files migrate unchanged; every new field defaults to the previous full-auto,
  straight-shot hitscan behavior. `fire-mode` now accepts `projectile` in addition to `hitscan`.
- `.fpsobj` **v11** adds the `weapon` sounds `equip-sound` (raised), `holster-sound` (lowered) and
  `throw-sound` (grenade thrown), all `.fpscue`. v10 files migrate unchanged with no sounds.
- `.fpsdamage` (`fps-damage-table 1`): one `target <type>` or `player <type>` record per damage type
  (`bullet`, `high-calibre`, `explosive`, `melee`, `impact`) with a multiplier in 0..10. Missing
  records keep 1; a grenade/explosion's radial damage uses the target multiplier of its type.
- `project.fpssettings` **v4** adds repeated `loadout-item <.fpsitem>` records, the default loadout
  Play gives the player in order (replacing the old hardcoded starter list). v3 migrates empty.
- `project.fpssettings` **v5** adds `damage-table <.fpsdamage>`. v4 migrates with the default table.
- `.fpsobj` **v12** adds the `pickup` component: `item` (`.fpsitem`), `count` (1..1000) and `radius`
  (0.1..10 m). Play spawns a collectable weapon pickup at each entity carrying one; placed pickups
  return after Reset. v11 files migrate unchanged.

## Generated / editor-state files (do not hand-edit)

| File | Purpose | Unreal equivalent |
|---|---|---|
| `.fps-resource-index` | Stable resource ids for project assets | Asset Registry cache (`AssetRegistry.bin`) |
| `.fps-editor-content` | Content collections and tags | Collections (`Saved/Collections`) |

## Imported source files (industry standard, same as Unreal)

| Kind | Extensions |
|---|---|
| Meshes | `.glb`, `.gltf` + `.bin` (OBJ via `scripts/convert-obj-to-glb.py`) |
| Textures | `.png`, `.jpg`, `.bmp` |
| Audio | `.wav` (PCM; see `scripts/convert-weapon-audio.py`) |

## Not implemented yet

| Unreal | Purpose | Tracking |
|---|---|---|
| `.uplugin` | Plugin descriptor | issue #7 |
| `.pak` / `.utoc` / `.ucas`, `.uexp` / `.ubulk` | Cooked, packaged builds | issues #81, #82 |

When adding a new asset type: give it its own `.fps*` extension, a signature + version header, a
migration path, round-trip tests, a row in this table, and an ADR.

### Project settings version 4 (ADR 0063, part 9)

`fps-project-settings 4` adds `default-ui-style "<path>.fpsuistyle"` (empty = none). Version 3
files load with an identity migration.

### Button style reference (ADR 0063, part 9)

A Button's `style "<path>.fpsuistyle"` is optional. Empty uses `default-ui-style`. The field is
written only when it is not empty, so existing `.fpsui` files are unchanged.

### Text style reference (ADR 0063, part 10)

A Text widget's `style "<path>.fpsuistyle"` is optional and read only for Text (not Rich Text).
The style's Normal `foreground` and `font-size` replace the widget's colour and font size. The field
is written only when it is not empty, so existing `.fpsui` files are unchanged.

### Widget animations (ADR 0063, part 11)

`fps-ui 4` adds animation blocks after the widget tree. Version 3 files load with an identity
migration.

```
animation "Fade In" 0.5
key "Title" opacity 0 0 linear
key "Title" opacity 0.5 1 ease-out
key "Panel" tint 0 1 1 1 1 linear
endanimation
```

Tracks: `opacity`, `translation-x`, `translation-y`, `scale-x`, `scale-y`, `angle`, `tint` (four
values), `visibility` (0 to 4). Easings: `linear`, `ease-in`, `ease-out`, `ease-in-out`.
