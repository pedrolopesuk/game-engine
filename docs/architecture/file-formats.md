# File formats

Every authored engine file is versioned UTF-8 text (diffable, mergeable and editable by agents).
Unlike Unreal, where nearly everything is a binary `.uasset` and the type lives inside the file, each
asset type here has its own extension. Format details and migrations live in the linked ADRs and in
`serialization.md`.

## Engine files and their Unreal equivalents

| Extension | What it is | Unreal equivalent | Reference |
|---|---|---|---|
| `.fpsproj` | Project file | `.uproject` | `resources.md` |
| `.fps` | Scene / level | `.umap` | ADRs 0038, 0049, 0050, 0051 (scene v17) |
| `.fpsobj` | Game Object Blueprint (incl. Light component: Directional/Point/Spot/Sky Light) | Blueprint `.uasset` | ADRs 0037, 0048, 0050, 0051 (v5) |
| `.fpsgraph` | Visual script graph | Blueprint graph (inside `.uasset`) | `visual-scripting.md`, ADR 0030 |
| `.fpsphysmat` | Physical Material | Physical Material `.uasset` | ADR 0048 |
| `.fpsfx` | Effect (emitter list, optional transient light) | Niagara System `.uasset` | ADRs 0048, 0050 (v2) |
| `.fpscue` | Sound Cue | Sound Cue / MetaSound `.uasset` | ADR 0048 |
| `.fpsdestruct` | Destruction preset | Geometry Collection / Chaos settings `.uasset` | ADRs 0047, 0048 |
| `.fpsmesh` | Cooked mesh | Static/Skeletal Mesh `.uasset` | `resources.md` |
| `.fpstable` | Data table | Data Table `.uasset` | `gameplay-data.md`, ADR 0025 |
| `.fptags` | Gameplay tag list | `Config/DefaultGameplayTags.ini` | `gameplay-data.md` |
| `.fpsinput` | Input actions and contexts | Input Action / Input Mapping Context `.uasset` | issue #16 |
| `.fpsnav` | Baked navigation | NavMesh data stored in the level | `navigation.md` |
| `project.fpssettings` | Project settings (defaults, effect pools and lights, debris budget, local light shadow budget) | `Config/Default*.ini` | ADRs 0048, 0050, 0051 |
| `.cfg` (`player.cfg`, `weapon.cfg`) | Legacy sandbox tuning | `.ini` | `runtime.md` |

### Light versions (ADRs 0050, 0051)

- `.fpsobj` v4 added the `light` component; **v5** adds `shadow-bias`, `shadow-slope-bias`,
  `atmosphere-sun`, `sky-source`, `lower-color` and type `sky` (3). Older files load unchanged
  (omitted fields keep defaults).
- Scene v16 added the per-entity `light` / `audio` records; **v17** appends `<shadow-bias>
  <shadow-slope-bias> <atmosphere-sun> <sky-source> <lower-r> <lower-g> <lower-b>` to a present
  `light` record (v16 migrates with `0.5 0.5 0 0 0.07 0.065 0.055`).
- `project.fpssettings` (still version 1, additive): `max-shadowed-lights`, `shadow-resolution`,
  `shadow-layers`.

## Generated / editor-state files (do not hand-edit)

| File | Purpose | Unreal equivalent |
|---|---|---|
| `.fps-resource-index` | Stable resource ids for project assets | Asset Registry cache (`AssetRegistry.bin`) |
| `.fps-editor-content` | Content Drawer collections and tags | Collections (`Saved/Collections`) |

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
