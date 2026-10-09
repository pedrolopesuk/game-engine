# File formats

Every authored engine file is versioned UTF-8 text (diffable, mergeable and editable by agents).
Unlike Unreal, where nearly everything is a binary `.uasset` and the type lives inside the file, each
asset type here has its own extension. Format details and migrations live in the linked ADRs and in
`serialization.md`.

## Engine files and their Unreal equivalents

| Extension | What it is | Unreal equivalent | Reference |
|---|---|---|---|
| `.fpsproj` | Project file | `.uproject` | `resources.md` |
| `.fps` | Scene / level | `.umap` | ADRs 0038, 0049, 0050 (scene v16) |
| `.fpsobj` | Game Object Blueprint (incl. Light component) | Blueprint `.uasset` | ADRs 0037, 0048, 0050 (v4) |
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
| `project.fpssettings` | Project settings (defaults, effect pools and lights, debris budget) | `Config/Default*.ini` | ADRs 0048, 0050 |
| `.cfg` (`player.cfg`, `weapon.cfg`) | Legacy sandbox tuning | `.ini` | `runtime.md` |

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
