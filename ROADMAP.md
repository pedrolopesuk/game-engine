# FPS Engine Roadmap

> Canonical human-readable roadmap. Derived 2026-10-06 from repository inspection (SPECIFICATION.md, `docs/agent/status.md`, ADRs 0001-0015, source tree, git history). `SPECIFICATION.md` remains the implementation contract for the milestone it governs (M0-M4 and the M5-M8 outline); this document extends it and reorganizes **future** work only. GitHub milestones/issues are generated from `scripts/roadmap/roadmap_data.py`.

## 1. Vision (Level 0)

An **Unreal-class, general-purpose engine, initially optimized around AAA FPS**, with a professional integrated editor and an AI-native development workflow.

"Unreal-class" means **capability parity, not code or architecture parity**. We keep our own architecture: C++20, CMake/Ninja, SDL3, Vulkan behind engine interfaces, Jolt, ResourceManager with stable IDs, `GameObjectBlueprint`/`GameObjectInstance`, typed components, explicit runtime/editor boundary, test-driven vertical slices, no fake stubs.

A system is **mature only when all eight facets exist**: (1) runtime foundation, (2) runtime production capability, (3) editor authoring, (4) dedicated editor/tool, (5) advanced/AAA capability, (6) debugging/profiling, (7) automation/content pipeline, (8) extensibility/plugin support. A runtime that can only be driven by editing files is not Unreal-class.

Status vocabulary: `DONE`, `FOUNDATION ONLY`, `PARTIAL`, `MISSING`, `PLANNED`, `DEFERRED`, `OPTIONAL`, `EXPERIMENTAL`.
Priority: **P0** foundation/architectural blocker - **P1** required for production FPS - **P2** major Unreal-level capability - **P3** advanced AAA - **P4** specialized/optional - **P5** experimental.

## 2. Current state (verified against the repository)

| Milestone | Brief claim | Repository truth |
|---|---|---|
| M0 Foundation | COMPLETE | DONE |
| M1 Renderer/3D | COMPLETE | DONE (as a *foundation*; see gaps) |
| M2 Playable FPS | COMPLETE | DONE |
| M3 Editor Foundation | COMPLETE | DONE (as a *foundation*) |
| M4.1 Resources | COMPLETE | DONE |
| M4.2 / M4.3 Game objects / Blueprint authoring | COMPLETE | DONE as typed composition + Inspector authoring. **Not** visual scripting. |
| M4-VS1 Starter FPS | COMPLETE | DONE |
| M4.4 Animation Foundation | COMPLETE | DONE as foundation: CPU skinning, one skin, one clip component. |
| **M4.5 Audio Foundation** | COMPLETE | **ACCEPTED.** Physical-device listening passed 2026-10-06: rifle shot, positional loop/distance attenuation, pause/resume and stop. Commit `0c28b4d`. |
| **M4.6 Navigation** | COMPLETE (foundation) | **ACCEPTED.** Recast/Detour bake, versioned nav resource, path query/follow, editor bake/stale workflow and editor/runtime visualization. Static box colliders/single tile only. |
| **M4.7 Basic Bot Foundation** | IMPLEMENTED | One scene-backed bot consumes navigation, raycast LOS, reaction/aim tuning and Combat. Debug/Release integration pass; native visual check pending. |

Repository facts that shape the plan: `engine/` has animation, audio, core, navigation, physics, platform, renderer, resources and scene; `gameplay/fps` = Player + Combat; `projects/fps-editor` is dominated by one ~4.3k-line `main.cpp`; `engine/renderer/renderer.cpp` is ~2.6k lines with no render graph; animation vertex updates wait for device idle. 20 CTest suites. Deps: spdlog, SDL3, Vulkan-Headers, Jolt, Dear ImGui, cgltf, stb, miniaudio, Recast and Detour. EnTT is *not* currently in use. No CI GitHub issues/milestones existed.

### What each foundation is NOT

| Foundation | It is | It is not |
|---|---|---|
| Blueprint (M4.2/4.3) | Typed reusable object resource + Inspector + overrides | Graph editor, VM, events, functions, variables, debugger, interfaces, inheritance |
| Animation (M4.4) | Clip playback, CPU skinning, clip Inspector | Graphs, state machines, blending, editor/timeline, IK, retargeting, compression, GPU skinning |
| Audio (M4.5) | PCM16 mono WAV, 32 voices, attenuation/pan, emitter component | Mixer, streaming, compressed formats, spatializer/HRTF, occlusion, editor, graph audio |
| Editor (M3) | Outliner, Inspector, Content Drawer, play/stop, one-document Blueprint editing | Docking, multi-asset editors, content browser, transactions across assets, plugins |
| Resources (M4.1) | Stable IDs, lifecycle, reload, deps for loaded assets | Asset Registry, cooking, DDC, redirectors, validation, thumbnails |
| Renderer (M1) | Vulkan forward renderer foundation | Render graph, PBR/material graph, shadows, GI, post, virtual geometry, profiling |

## 3. Unreal benchmark and classification

Primary sources: Epic's [UE 5.7 release notes](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-5-7-release-notes) and Mass/StateTree documentation. 5.7 per Epic: **PCG and Substrate graduated to Production**, **MegaLights Beta**, Nanite Foliage, PCG GPU compute, Procedural Vegetation Editor and an AI Assistant **Experimental**; Mass Replication was Experimental as of the cited docs. Classifications below beyond those points come from general knowledge of UE 5.x and **must be re-verified against current docs when each issue is scheduled**.

| Class | Unreal systems |
|---|---|
| CORE | Actor/component model, gameplay framework, Enhanced Input, Content Browser, Asset Registry, Details panel, Blueprint, material editor/instances, Animation Blueprint/state machines/blend spaces/montages, Sequencer, UMG, Chaos physics basics, navigation/Recast, Behavior Trees, Gameplay Tags, Data Assets/Tables, cooking/packaging, Insights, automation |
| PRODUCTION | Nanite, Lumen, Virtual Shadow Maps, TSR, World Partition/Data Layers/OFPA/HLOD, Niagara, MetaSounds, Control Rig/IK Rig/Retargeter, Gameplay Ability System, State Tree, Smart Objects, EQS, Landscape, Foliage, Water, PCG, Substrate (5.7), Replication/Iris, Common UI, Movie Render Queue, Virtual Textures |
| OPTIONAL | Path tracer, hardware RT, Chaos Vehicles, cloth, Mass Entity, Motion Matching (production-leaning, large), Geometry Script/Modeling, Game Features |
| EXPERIMENTAL | MegaLights (Beta), Mass Replication, Procedural Vegetation Editor, Unreal AI Assistant, Mover (verify status) |
| DEPRECATED/REPLACED | Matinee, Cascade (-> Niagara), legacy Sound Cue-only workflows (-> MetaSounds), Legacy input (-> Enhanced Input), Behavior Trees partially superseded by State Tree for some uses, World Composition (-> World Partition), Replication Graph (-> Iris direction) |
| SPECIALIZED / PLUGIN | nDisplay, in-camera VFX, DMX, Live Link, Composure, media framework, LED/stage tools, timecode/genlock, MetaHuman |
| NOT RELEVANT (now) | Proprietary console SDK work (no SDK access), Mobile-first rendering, enterprise/Datasmith CAD pipelines |

## 4. Phases and milestones (Level 1)

Future work is reorganized from dependency analysis. Completed milestones M0-M4.5 are kept historically; spec M4.6-M4.8, M5 (AI dev), M6 (multiplayer), M7 (production rendering) and M8 are **absorbed into the R-series below** (spec numbering mapped in column 3). Unlike the spec's ordering, **editor/platform foundations (R2) are inserted before Blueprint graphs, specialized editors and production rendering**, because every one of them needs reflection, transactions, module boundaries, an asset registry and a shared graph editor.

| GitHub milestone | Scope | Spec mapping | Gate |
|---|---|---|---|
| **R1 M4 Completion** | M4.6 Navigation, M4.7 Bots, M4.8 Packaged Sandbox (M4.5 sign-off passed 2026-10-06) | M4.5-M4.8 | M4 exit criteria |
| **R2 Engine & Editor Platform** | Reflection, serialization/versioning, modules/plugins, transactions, editor architecture, asset registry, content browser, import pipeline, level tools, editor scripting | new (spec M3/M4 follow-ups) | P0 blockers cleared |
| **R3 Gameplay Framework & Visual Scripting** | Game framework, input, tags/data, Blueprint runtime/editor/debug, abilities, save | new (spec "full visual scripting" deferred) | |
| **R4 Renderer Production Core** | Render graph, PBR, material graph, lighting/shadows, post, mesh/texture pipelines, GPU debug | spec M7 (part) | |
| **R5 Animation Production** | Anim graph/editors/IK/compression/motion matching | spec M7 (part) | |
| **R6 Audio Production** | Mixer, editor, spatial, graph | spec M7 (part) | |
| **R7 Physics & FPS Track** | Physics layer, ragdoll, destruction, vehicles, movement, weapons, damage, modes | new | |
| **R8 AI-Native Development** | Expanded M5 | spec M5 | R1 + editor scripting |
| **R9 Multiplayer** | Net foundation -> replication -> prediction -> ops -> tools -> scale | spec M6/M8 | R3 gameplay framework |
| **R10 World Systems** | Streaming, partition, HLOD, landscape, foliage/water/sky | spec M7 (part) | |
| **R11 Advanced Rendering** | GI, virtual geometry, VT/upscalers, advanced materials, RT | spec M7 (part) | R4 |
| **R12 VFX, PCG, Cinematics, UI** | Particles+editor, PCG, Sequencer, runtime UI+designer | spec M7 (part) | |
| **R13 AI Gameplay** | Advanced nav, perception, BT, State Tree, EQS, crowds | beyond M4.7 | R1 |
| **R14 Production Pipeline & Tooling** | Cook, patch, profiler, automation, crash, SCM, localization/accessibility | spec M8 | |
| **R15 Specialized, Platform & XR** | Platforms, XR, virtual production | out-of-scope in spec | |

R-series are **capability groups, not a strict waterfall**: R2 gates most others; R4/R5/R6/R7/R8/R9 can progress in parallel once R2 and their named dependencies exist.

### Dependency chains

```
Resources -> Reflection -> Serialization -> Asset Registry -> Content Browser -> Specialized Asset Editors
Reflection + Gameplay Framework -> Blueprint Runtime -> Blueprint Editor (shared Graph Editor) -> Material/Anim/Audio/VFX/PCG/BT editors
Animation runtime -> Anim editors -> Anim graph editor -> IK/Retarget -> Motion Matching
Audio foundation -> Mixer -> Audio Editor -> Audio Graph
M4.6 Nav -> M4.7 Bots -> Perception/BT -> State Tree/EQS -> Crowds/Mass-class
Render graph -> PBR -> Lighting/Shadows -> GI -> Virtual geometry -> Production rendering
World streaming -> World Partition -> HLOD -> Open world
Gameplay framework -> Net foundation -> Replication -> Prediction -> Scale -> Competitive FPS netcode
Asset Registry + Packaged Sandbox -> Cook/Package -> Patch/DLC; Editor scripting -> AI agent core -> editor agent -> autonomous loops
```

## 5. Capability matrix (Levels 2-3)

Columns: Unreal capability -> our equivalent | status | current implementation | main missing | pri | depends | phase | Ed / RT / Plug | issue.
`Ed` = editor tool needed, `RT` = runtime needed, `Plug` = plugin/specialized.

### Foundation, editor, content

| Unreal capability | Ours | Status | Current | Missing | Pri | Depends | Ph | Ed/RT/Plug |
|---|---|---|---|---|---|---|---|---|
| UObject reflection / Details | Property reflection | MISSING | hand-written per-component Inspector/serialization | everything | P0 | - | R2 | Y/Y/N |
| Asset serialization/versioning/OFPA | Versioned formats | PARTIAL | `.fps` v1-7, `.fpsobj` v1, `.fpsmesh` v2 | migration framework, per-entity files | P0 | reflection | R2 | N/Y/N |
| Modules/Plugins | Module+plugin system | MISSING | static CMake libs | load phases, manifests, enable/disable | P0 | reflection | R2 | Y/Y/Y |
| Transactions/Undo | Unified transactions | PARTIAL | per-document snapshot undo | cross-asset, scene+asset | P0 | reflection | R2 | Y/N/N |
| Editor shell/docking/workspaces | Editor platform | FOUNDATION ONLY | ImGui window; incremental menu/Outliner modules, Scene+Blueprint tabs, command palette | docking, full module extraction, multi-asset editors, workspace settings | P0 | plugins, transactions | R2 | Y/N/N |
| Asset Registry/Reference Viewer/Validation | Asset Registry | FOUNDATION ONLY | Issue #10 first slice: in-memory scan, ResourceManager graph queries, explicit path refresh, headless validation | registry persistence, scene/project references, tags, redirectors, file watcher | P0 | serialization | R2 | Y/Y/N |
| Content Browser | Content Browser | PARTIAL | Issue #11 first slice: search/kind/validation filters, versioned collections/tags, transactional rename/reference fix-up, registry reference action | GPU thumbnails/previews, bulk/folder ops, redirectors, watching, drag/drop and broad migration | P1 | registry, shell | R2 | Y/N/N |
| Import/Interchange/DDC/Factories | Import pipeline | PARTIAL | glTF, WAV, bitmaps; hash-keyed reload | factories, reimport, DDC, FBX decision | P1 | plugins, registry | R2 | Y/Y/N |
| Level Editor tools | Scene tools | PARTIAL | transform gizmo, basic ops | snapping, grid, copy/paste, multi-edit | P1 | transactions | R2 | Y/N/N |
| Python/Commandlets/Editor Utility | Editor automation | MISSING | scripts/ + tests | command API, headless runner | P2 | plugins, registry | R2 | Y/N/N |
| Console/Log/CVars | Dev console | PARTIAL | spdlog, command line | console, categories, filtering | P1 | shell | R2 | Y/Y/N |
| Source control | SCM integration | MISSING | plain Git | LFS, locking, diff/merge tooling | P2 | serialization | R14 | Y/N/N |

### Gameplay, input, scripting

| Unreal | Ours | Status | Current | Missing | Pri | Depends | Ph | Ed/RT/Plug |
|---|---|---|---|---|---|---|---|---|
| Actor/Component model | Scene entities + typed components | PARTIAL | closed set (Mesh/Collider/Weapon/Animation/Audio) | open registration, lifecycle, tick | P0 | reflection | R3 | Y/Y/N |
| GameMode/State/Controller/Pawn/Character | Gameplay framework | MISSING | `Player`, `Combat` classes | all framework, possession, spawning, timers | P0 | reflection | R3 | Y/Y/N |
| Enhanced Input | Input framework | FOUNDATION ONLY | SDL3 raw input, fixed timing | contexts, rebind, gamepad, hotplug | P1 | - | R3 | Y/Y/N |
| Gameplay Tags / Data Assets / Tables | Tags & data | FOUNDATION ONLY | Issue #17 first slice: deterministic hierarchical tag registry, ResourceManager-backed typed BotTuning table, StarterBot consumer, read-only Content Drawer | tag manager/editor, table editing, generic schemas/data assets, migrations | P1 | reflection, registry | R3 | Y/Y/N |
| **Blueprint** | **GameObjectBlueprint -> Visual scripting** | **FOUNDATION ONLY** | typed composition + Inspector; bounded VM with ResourceManager-backed `.fpsgraph` ScriptComponent and shared editor Play/sandbox lifecycle + hit events | graph authoring/debugger, broader node language, macros, interfaces, inheritance, active hot reload | P1 | reflection, framework | R3 | Y/Y/N |
| Blueprint Editor / Debugger | Blueprint graph editor | MISSING | Inspector | graph, nodes, search, breakpoints, watches | P1 | BP runtime, shell | R3 | Y/N/N |
| GAS | Ability system | MISSING | - | attributes/effects/abilities | P2 | tags, BP | R3 | Y/Y/N |
| SaveGame/checkpoints | Save system | MISSING | scene file only | runtime state | P2 | serialization | R3 | Y/Y/N |
| Game Features | Feature activation | DEFERRED | - | - | P3 | plugins | R3 | Y/Y/Y |

### Rendering

| Unreal | Ours | Status | Current | Missing | Pri | Depends | Ph | Ed/RT/Plug |
|---|---|---|---|---|---|---|---|---|
| RDG / shader system | Render graph + shader cache | MISSING | monolithic Vulkan forward renderer | passes, lifetimes, allocator, permutations, async compute | P0 | - | R4 | N/Y/N |
| Materials / Instances | PBR + instances | FOUNDATION ONLY | simple material/texture | PBR, instances, IBL, decals, translucency | P1 | render graph | R4 | Y/Y/N |
| Material Editor | Material graph | MISSING | - | graph, functions, preview, compile | P1 | PBR, graph framework | R4 | Y/Y/N |
| Lights/Shadows | Dynamic lighting | FOUNDATION ONLY | one hard-coded directional Lambert term in `scene.vert`; no shadows | CSM, point/spot, clustered, fog | P1 | render graph | R4 | Y/Y/N |
| Post / TSR/TAA | Post stack | MISSING | HUD only | tonemap, bloom, TAA, AO, SSR | P1 | render graph | R4 | Y/Y/N |
| Static/Skeletal mesh, ISM, LOD | Mesh pipeline | PARTIAL | CPU skinning, per-entity buffers | GPU scene, instancing, LOD, GPU skinning, culling | P1 | render graph | R4 | Y/Y/N |
| Texture streaming | Texture pipeline | PARTIAL | stb decode | BCn/KTX2, mips, streaming | P1 | import | R4 | Y/Y/N |
| Profiling / viewmodes / RenderDoc | GPU debug | PARTIAL | validation layers in tests | markers, timings, viz modes | P1 | render graph | R4 | Y/N/N |
| Lumen | GI/reflections | MISSING | - | all | P3 | lighting | R11 | Y/Y/N |
| Nanite | Virtualized geometry | MISSING | - | all | P3 | mesh pipeline | R11 | Y/Y/N |
| VSM | Shadow system | MISSING | - | evaluate vs. CSM | P3 | lighting | R11 | N/Y/N |
| Virtual / Runtime VT | VT | MISSING | - | all | P3 | textures | R11 | Y/Y/N |
| Substrate | Layered materials | MISSING | - | all | P3 | material editor | R11 | Y/Y/N |
| Hardware RT / Path tracer | RT/reference | OPTIONAL | - | - | P4 | GI | R11 | N/Y/Y |
| Upscalers | DLSS/FSR/XeSS | MISSING | - | - | P3 | post | R11 | N/Y/N |

### World

| Unreal | Ours | Status | Current | Missing | Pri | Depends | Ph | Ed/RT/Plug |
|---|---|---|---|---|---|---|---|---|
| Level streaming / LWC / Level Instances | World streaming | MISSING | single in-memory scene | all | P2 | serialization | R10 | Y/Y/N |
| World Partition / Data Layers / OFPA | Partition system | MISSING | - | all | P2 | streaming | R10 | Y/Y/N |
| HLOD | HLOD | MISSING | - | all | P3 | partition | R10 | Y/Y/N |
| Landscape | Terrain | MISSING | - | all | P2 | streaming | R10 | Y/Y/N |
| Foliage / Water / Sky | World dressing | MISSING | - | all | P3 | landscape | R10 | Y/Y/N |
| Modeling Mode / Geometry Script | Geometry tools | DEFERRED | - | - | P3 | scene tools | R10 | Y/N/N |

### Animation, audio, physics

| Unreal | Ours | Status | Current | Missing | Pri | Depends | Ph | Ed/RT/Plug |
|---|---|---|---|---|---|---|---|---|
| Skeletal anim playback | `AnimationSystem` | FOUNDATION ONLY | CPU skinning, 1 skin, LINEAR/STEP clips | scale, GPU skinning | - | - | done/R4 | - |
| Anim BP / state machine / blend space / montage / notify | Anim graph runtime | FOUNDATION ONLY | `.fpanim` state/blend runtime assigned through AnimationComponent and consumed by editor Play/sandbox | montages/curves/sync groups/Anim LOD, graph editor, graph-driven locomotion acceptance character | P1 | mesh pipeline | R5 | Y/Y/N |
| Persona (sequence/skeleton editors) | Anim editors | MISSING | clip Inspector | timeline, curves, notifies, preview | P1 | runtime, shell | R5 | Y/N/N |
| Control Rig / IK Rig / Retargeter | IK & retargeting | MISSING | - | all | P2 | anim graph editor | R5 | Y/Y/N |
| Motion Matching / Pose Search | MM | MISSING | - | all | P3 | anim pipeline | R5 | Y/Y/N |
| Audio Mixer / Submixes / Attenuation | Audio mixer | FOUNDATION ONLY | 32 voices, gain, panning, attenuation | mixer, streaming, compression | P1 | M4.5 sign-off | R6 | Y/Y/N |
| Audio editors | Audio editor | MISSING | emitter Inspector | waveform, attenuation, meters | P1 | mixer | R6 | Y/N/N |
| Spatialization / occlusion / reverb | Spatial audio | MISSING | equal-power pan | HRTF, occlusion, reverb | P2 | mixer | R6 | Y/Y/N |
| MetaSounds | Audio graph | MISSING | - | all | P3 | audio editor | R6 | Y/Y/N |
| Chaos basics | Jolt wrapper | FOUNDATION ONLY | Jolt world; issue #42 first slice adds filtered ray/sphere/capsule queries, reflected materials, fixed joint and debug-data export | character mover, async stepping, profiling, authored joints/editor viewer | P1 | - | R7 | Y/Y/N |
| Physics Asset / ragdoll | Ragdoll | MISSING | - | all | P2 | anim | R7 | Y/Y/N |
| Destruction / Vehicles / Cloth | - | MISSING | - | all | P3 | physics | R7 | Y/Y/N |

### VFX, PCG, cinematics, UI

| Unreal | Ours | Status | Current | Missing | Pri | Depends | Ph | Ed/RT/Plug |
|---|---|---|---|---|---|---|---|---|
| Niagara + editor | VFX runtime/editor | MISSING | - | all | P2 | render graph, graph editor | R12 | Y/Y/N |
| PCG | PCG framework | MISSING | - | all | P3 | partition | R12 | Y/Y/N |
| Sequencer / Movie Render Queue | Cinematics | MISSING | - | all | P2 | anim, audio | R12 | Y/Y/N |
| UMG / Common UI | Runtime UI + designer | MISSING | hard-coded renderer HUD text | all | P1 | input, render graph | R12 | Y/Y/N |

### AI, networking, pipeline, tooling

| Unreal | Ours | Status | Current | Missing | Pri | Depends | Ph | Ed/RT/Plug |
|---|---|---|---|---|---|---|---|---|
| Navigation / Recast | Navigation | FOUNDATION ONLY (M4.6) | Recast bake from static box colliders, versioned `.fpsnav`, Detour query/follow, editor overlay | dynamic/streamed nav, non-box colliders, links, multi-agent | P0 | - | R1 | Y/Y/N |
| AI Controller / simple bot | M4.7 bots | FOUNDATION ONLY | gameplay::Bot; one configured bot, LOS, Detour movement and Combat; verification tracked in status.md | production AI framework, shared controller health, editor tuning UI | P1 | nav | R1 | Y/Y/N |
| Perception / BT / Blackboard (+editors) | AI framework | MISSING | - | all | P2 | bots, graph editor | R13 | Y/Y/N |
| State Tree / EQS / Smart Objects | - | MISSING | - | all | P2 | BT | R13 | Y/Y/N |
| Mass Entity | Crowd framework | DEFERRED | - | - | P3 | nav | R13 | N/Y/N |
| Replication / RPC / prediction / servers | Networking | MISSING | none (spec 3.3 boundary only) | all | P1 | gameplay framework | R9 | Y/Y/N |
| Iris / Replication Graph / net physics | Scalable replication | MISSING | - | all | P3 | replication | R9 | N/Y/N |
| Online Subsystem | Online abstraction | MISSING | - | all | P2 | net | R9 | N/Y/Y |
| Cooking / Pak / Project Launcher | Cook & package | MISSING | M4.8 plans a package only | cooked formats, archives, targets | P1 | M4.8, registry | R14 | Y/Y/N |
| Patching / DLC | - | DEFERRED | - | - | P3 | cook | R14 | N/Y/N |
| Insights / Stat / profilers | Profiler & trace | MISSING | frame timing counter | all | P1 | shell | R14 | Y/Y/N |
| Automation / Functional tests | Test framework | PARTIAL | CTest 19 suites, GPU/visual scripts | functional, golden, perf, matrix | P1 | - | R14 | Y/Y/N |
| Crash Reporter | Crash diag | MISSING | - | all | P2 | cook | R14 | N/Y/N |
| Localization / accessibility | L10n & a11y | MISSING | - | all | P2 | UI | R14 | Y/Y/N |
| Platforms / XR / nDisplay / DMX / Live Link / Media | - | DEFERRED/OPTIONAL | Windows x64 only | all | P3-P4 | various | R15 | Y/Y/Y |
| (our own) AI-native dev | Agent system | MISSING | AGENTS.md convention only | all | P1 | R1, scripting | R8 | Y/N/N |

## 6. FPS capability track

Owned by **R7** (movement, weapons, damage/inventory, modes) and consumers elsewhere:
movement (sprint/crouch/prone/slide/vault/mantle/ladder/zipline/lean/stance) -> `fps-movement`; weapons (firearms, melee, projectiles, hitscan, recoil/spread, ballistics/penetration/ricochet, ADS/scopes/reticles, attachments, reload, camera recoil/shake, FP animation) -> `fps-weapons`; health/armor/shields/inventory/equipment/pickups/interaction/doors/elevators -> `fps-damage-inv`; teams/objectives/respawn/scoreboard/kill feed/spectator -> `fps-modes`; HUD -> `ui-runtime`; vehicles/destructibles -> R7 P3; bots/cover/squads -> R1/R13; prediction/lag compensation/replay/anti-cheat boundaries -> R9; FPS profiling -> R14. **Current:** hitscan Combat, walk/jump player, fall-death only.

## 7. M5 AI-native development (expanded) - R8

Spec M5 is preserved as issue `ai-dev-core` (agent tool interface, bounded context, permissions, audit, rollback). Expanded by `ai-dev-editor` (scene/asset understanding, visual verification), `ai-dev-loops` (approved autonomous loops, architecture enforcement, reproducibility) and `ai-dev-content` (generation of Blueprints/materials/VFX/animation; **deferred** until those graph editors exist). Invariant: provider integration is development-only; no runtime network/provider dependency.

## 8. Highest-priority next work

1. M4.8 Packaged Sandbox (finish the remaining M4 exit criteria).
2. Review M4.7 ADR 0017's bot-tuning ownership proposal during slice acceptance.
3. Start **R2 P0 ADRs in parallel**: reflection, serialization/versioning, module/plugin boundary, editor architecture split. These are the biggest architectural risk if deferred, because each new component/editor increases migration cost.
4. Render graph ADR (R4) - gates all rendering and thumbnails.

M4.6 is accepted and M4.7 is implemented with Release/manual verification pending. M4.8 remains next in R1 specification order. R2+ implementation must not begin until M4 exit unless the owner explicitly approves ADR-only work.

## 9. Intentionally excluded or deferred

Source/ABI compatibility with Unreal; UObject/GC replication; proprietary console implementation (needs SDK/NDA); mobile-first renderer; Datasmith/CAD; MetaHuman-class facial pipeline (revisit in R5 P4); Matinee/Cascade/legacy input (deprecated upstream); Mass Entity and Game Features (deferred until a consumer exists, per "no framework without consumer").

## 10. Decisions needing a human

1. **Reflection approach** (macros vs constexpr descriptors vs generator) - drives everything in R2/R3.
2. **Visual scripting execution** (bytecode VM vs C++ codegen) and whether Blueprint inheritance replaces or layers over `GameObjectBlueprint`.
3. **ECS**: spec says EnTT initially; repo does not use it. Decide before gameplay framework.
4. **UI toolkit**: stay on Dear ImGui (docking branch) or move editor to a custom widget layer for professional docking/graph editing.
5. **Reorder spec?** This roadmap places editor/platform and gameplay framework before M5 AI dev's expansion but keeps M5 core right after M4. SPECIFICATION.md section 11 needs a reviewed update if accepted.
6. **GI/virtual geometry strategy** (own implementation vs staged simplified) - research ADR at R11 start.
7. **Networking library** and **navigation library** selection (spec 3.1 dependency reviews).
8. **Hardware floor** (Vulkan 1.1 today) vs ray tracing/mesh shaders.
9. M4.5 physical audible acceptance passed 2026-10-06; Recast/Detour admission is recorded in `LICENSES.md` and ADR 0016.

## 11. GitHub artifacts

Labels: `area:*` (24), `priority:p0-p5`, `status:*`, `roadmap`. 15 milestones (R1-R15). One issue per major system (generated; titles unique; none closed/deleted by the sync tool). Project "FPS Engine Roadmap" fields: Status, Priority, Area, Phase, Dependencies, Target milestone. Re-run `python scripts/roadmap/sync_github.py --apply [--project]` after editing `roadmap_data.py`; it only adds missing items.
