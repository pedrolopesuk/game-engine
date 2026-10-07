"""Single source of truth for GitHub roadmap artifacts (labels, milestones, issues).

Rendered into issues by sync_github.py. Strings use ' | ' to separate bullet items.
Status words: DONE, FOUNDATION_ONLY, PARTIAL, MISSING, PLANNED, DEFERRED, OPTIONAL, EXPERIMENTAL.
"""

AREAS = [
    "foundation", "renderer", "materials", "lighting", "world", "physics", "animation", "audio",
    "vfx", "pcg", "ai", "navigation", "gameplay", "ui", "cinematics", "networking", "editor",
    "content-pipeline", "tooling", "platform", "localization", "accessibility", "collaboration",
    "ai-development",
]
PRIORITIES = {
    "p0": ("Required foundation / architectural blocker", "b60205"),
    "p1": ("Required for production FPS", "d93f0b"),
    "p2": ("Major Unreal-level capability", "fbca04"),
    "p3": ("Advanced AAA capability", "0e8a16"),
    "p4": ("Specialized / optional Unreal capability", "1d76db"),
    "p5": ("Experimental / research", "5319e7"),
}
STATUSES = ["foundation", "planned", "deferred", "experimental", "blocked", "next", "optional"]

MILESTONES = {
    "R1": ("R1 - M4 Completion", "Finish spec M4: M4.5 audible check, M4.6 Navigation, M4.7 Bots, M4.8 Packaged Sandbox."),
    "R2": ("R2 - Engine & Editor Platform", "Reflection, serialization, modules/plugins, transactions, asset registry, editor architecture, content browser, import pipeline."),
    "R3": ("R3 - Gameplay Framework & Visual Scripting", "Gameplay framework, input, tags/data assets, Blueprint graph runtime + editor, abilities, save."),
    "R4": ("R4 - Renderer Production Core", "Render graph, PBR, material graph, lighting/shadows, post, mesh/texture pipelines, GPU debugging."),
    "R5": ("R5 - Animation Production", "Anim graphs, state machines, editors, IK/retargeting, compression, motion matching."),
    "R6": ("R6 - Audio Production", "Mixer, streaming, spatial audio, audio editor, graph audio."),
    "R7": ("R7 - Physics & FPS Gameplay Track", "Production physics, ragdoll, destruction, FPS movement/weapons/damage/modes."),
    "R8": ("R8 - AI-Native Development (M5 expanded)", "Agent core (spec M5), editor-integrated agent, autonomous loops, AI-assisted content."),
    "R9": ("R9 - Multiplayer", "Spec M6 expanded: replication, prediction, servers, online services, net tooling, scale."),
    "R10": ("R10 - World Systems", "Streaming, World Partition equivalent, HLOD, landscape, foliage, water, sky."),
    "R11": ("R11 - Advanced Rendering", "GI/reflections, virtualized geometry, virtual textures, advanced materials, RT."),
    "R12": ("R12 - VFX, PCG, Cinematics, UI", "Particle system + editor, PCG, Sequencer, runtime UI + UI editor."),
    "R13": ("R13 - AI Gameplay", "Perception, behavior trees, State Tree, EQS, smart objects, crowds, advanced navigation."),
    "R14": ("R14 - Production Pipeline & Tooling", "Cook/package/patch, profiler, automation, crash diagnostics, source control, localization."),
    "R15": ("R15 - Specialized, Platform & XR", "Platforms, XR, virtual production and other optional Unreal-class capabilities."),
}

ISSUES = []


def I(key, title, area, pri, ms, status, goal, why, scope, out, deps, *rest):
    extra_areas = rest[-1] if rest and isinstance(rest[-1], tuple) else ()
    rest = [r for r in rest if not isinstance(r, tuple)]
    if not isinstance(deps, list):
        raise ValueError(f"{key}: deps not a list")
    if len(rest) != 6:
        print(f"WARN {key}: {len(rest)} trailing fields (want 6: impl, editor, runtime, tests, accept, unreal)")
        rest = (rest + [""] * 6)[:6]
    impl, editor, runtime, tests, accept, unreal = rest
    ISSUES.append(dict(key=key, title=title, area=area, pri=pri, ms=ms, status=status, goal=goal,
                       why=why, scope=scope, out=out, deps=deps, impl=impl, editor=editor,
                       runtime=runtime, tests=tests, accept=accept, unreal=unreal,
                       extra_areas=list(extra_areas)))


# ----------------------------------------------------------------------------- R1
I("m45-audible", "M4.5 closeout: human audible device verification", "audio", "p0", "R1", "next",
  "Complete the only open M4.5 acceptance item: a human confirms firing sound, looping emitter, stop and distance falloff on a real device.",
  "SPECIFICATION/status.md mark M4.5 as implemented but audibly unverified; the task brief calls it COMPLETE. Roadmap must not claim it until verified.",
  "Run documented manual steps | Record result in docs/agent/status.md and ADR 0015 | Flip status to COMPLETE",
  "Any audio feature work (mixer, streaming)", [],
  "Manual checklist only; no code unless the check fails.", "None.", "Headless-safe audio path unchanged.", "Existing headless audio tests stay green.",
  "Listener hears fire + loop; stop silences; falloff audible; recorded evidence committed.",
  "Audio baseline sign-off.")

I("m46-nav", "M4.6 Navigation Foundation", "navigation", "p0", "R1", "next",
  "Generate/load a versioned navigation representation from the arena; path query and path-following with validated failures; debug visualization.",
  "Prerequisite for bots (M4.7) and every later AI system. Spec section 11 M4.6.",
  "Select/pin nav solution (Recast/Detour candidate, review under 3.1) | Nav data resource through ResourceManager | Query + follow API | Editor/runtime debug draw",
  "Dynamic navmesh, multi-agent, links, streaming, crowds (see Advanced Navigation issue)", ["m45-audible"],
  "Keep library types behind engine boundary. Navmesh as a ResourceKind with stale-input detection. Bake from scene colliders, not render meshes.",
  "Debug visualization in Viewport; bake/rebuild action; stale-data diagnostic in Content Drawer.",
  "Query, reachability, tolerance-based path following.",
  "Route-around-obstacle, unreachable rejection, versioned/stale data, follow-within-tolerance tests; visualization manually inspected.",
  "Spec M4.6 acceptance criteria met; no AI claims.",
  "Navigation System / Recast (basic).")

I("m47-bots", "M4.7 Basic Bot Foundation", "ai", "p1", "R1", "planned",
  "One data-driven FPS bot: nav movement, LOS perception, target selection, reaction time, aim error, small explicit state logic.",
  "First real consumer of navigation and weapon/health components; proves FPS loop vs. AI.",
  "Bot definition via GameObject component | Idle/Navigate/Engage/Defeated state logic | No privileged target state",
  "Behavior trees, EQS, perception framework, squads", ["m46-nav"],
  "Small explicit state machine; later replaced/hosted by Behavior Tree or State Tree issues without changing data contracts where possible.",
  "Bot component in Blueprint Inspector; debug overlay for state/perception.", "Fixed-step deterministic bot tick.",
  "Obstacle navigation, no perception through geometry, reaction delay, aim error from data, invalid config tests.",
  "Spec M4.7 acceptance criteria.", "AI Controller + simple AI (not BT).")

I("m48-package", "M4.8 Packaged Sandbox", "content-pipeline", "p0", "R1", "planned",
  "Reproducible Windows package command; packaged sandbox runs outside editor/source tree with useful missing-file diagnostics.",
  "First cook/package proof; foundation for the Cooking & Packaging Pipeline issue.",
  "Package script | Runtime asset/shader/binary inclusion | Clean-machine validation | Diagnostics",
  "Cook, pak files, patching, DLC, installers", ["m46-nav"],
  "Establish runtime-vs-editor binary separation; no source-tree path dependence.", "Optional: Package action in editor.",
  "Startup from package root.", "Clean-environment launch + FPS loop smoke test.",
  "Spec M4.8 acceptance and M4 exit criteria.", "Project Launcher (minimal).")

# ----------------------------------------------------------------------------- R2
I("reflection", "Property reflection & metadata system", "foundation", "p0", "R2", "planned",
  "Engine-owned reflection (types, fields, metadata, ranges, categories) that drives serialization, Inspector, graphs, scripting and net replication.",
  "Today each component has hand-written serialization, Inspector UI and validation. Every later editor/graph/net feature multiplies that cost. Architectural blocker.",
  "Design (C++20, no heavy codegen unless justified) | Register existing components | Generate Inspector + serialization from metadata | Versioned property migration",
  "Garbage collection, copying Unreal UObject/UPROPERTY semantics", [],
  "ADR required. Candidates: macro registration, constexpr descriptors, or build-time generator. Must keep library types behind boundaries.",
  "Inspector/Details panel auto-generated from metadata; customization hooks.", "Type descriptors available in runtime builds; editor-only metadata separable.",
  "Round-trip, migration, range-validation, Inspector generation tests across all existing components.",
  "Existing Mesh/Collider/Weapon/Animation/Audio components fully described by metadata; hand-written Inspector code removed for them.",
  "UObject reflection / UPROPERTY / Details panel customization.")

I("serialization", "Serialization, versioning & collaboration-safe formats", "content-pipeline", "p0", "R2", "planned",
  "Unified versioned serialization with migration, diff-friendly text, binary-for-heavy-data, and per-entity files for merge safety.",
  "Scene is one file with versions 1-7 hand-managed; one-file-per-entity is needed for open worlds and teams.",
  "Format policy ADR | Migration framework | Per-entity external files option | Stable IDs everywhere",
  "Cooked binary formats (see Cooking)", ["reflection"],
  "Keep human-readable source assets; define cooked-vs-source split now.", "Scene diff friendliness; format upgrade prompts.",
  "Version negotiation, graceful failure.", "Migration tests from every legacy version; merge-conflict fixtures.",
  "All current asset types load through one versioned pipeline; v1-v7 scenes still load.",
  "Asset serialization, One File Per Actor, redirectors.")

I("plugin-system", "Module & plugin architecture", "foundation", "p0", "R2", "planned",
  "Runtime/editor module separation, load phases, dependency declarations, feature registration, plugin enable/disable.",
  "Required to keep editor-only code out of runtime and to host custom asset types, editors, nodes. AGENTS.md forbids a generic plugin framework without a concrete consumer: the consumers are Content/Asset-type registration and editor tools.",
  "Module descriptors | Static-first, dynamic-load later decision | Asset type/editor tool registration | Plugin manifest and versioning",
  "Marketplace, binary ABI stability promises", ["reflection"],
  "ADR on static linking vs DLL plugins; MSVC ABI constraints; enforce no runtime->editor dependencies in CMake.",
  "Plugins panel; enable/disable with restart notice.", "Runtime-only plugins in packaged builds.",
  "Build-graph check that runtime targets never link editor modules; plugin load/unload tests.",
  "One real feature (e.g., audio or animation) delivered as a module registered via the system.",
  "Modules/Plugins, Editor/Runtime module types, Game Features (later).")

I("transactions", "Unified editor transaction & undo system", "editor", "p0", "R2", "planned",
  "Single transaction system covering scene, assets, graphs and multi-document edits.",
  "Undo currently exists as per-document snapshot history (Blueprint) and editor-local; every new editor needs it.",
  "Transaction scopes | Multi-object undo | Asset-document integration | Dirty tracking",
  "Collaborative real-time editing", ["reflection"],
  "Delta-based over reflected properties; bounded memory.", "Edit menu, history panel.", "Editor-only.",
  "Undo/redo fuzz tests across scene+Blueprint edits.", "All existing edits undoable in one coherent stack.",
  "Transactions / Undo history.")

I("editor-platform", "Editor architecture: modules, docking, workspaces, command palette", "editor", "p0", "R2", "planned",
  "Split the monolithic editor (projects/fps-editor/main.cpp ~4.3k lines) into modules; add docking, tabbed asset editors, layouts, command palette, shortcuts, preferences, project/world settings, console/log panels.",
  "A professional multi-asset-editor workflow is impossible with the current single-file shell. Every dedicated editor depends on this.",
  "Editor module split | Docking/tabs/layout persistence | Asset editor host API | Commands/shortcuts | Output log/console | Preferences/Project/World settings",
  "Any specific asset editor", ["plugin-system", "transactions"],
  "Dear ImGui currently; docking branch/decision recorded in ADR; keep M3 visual system.", "This IS the editor.", "Editor-only; none in runtime.",
  "Editor layout unit tests; native GUI workflow tests (existing editor-visual-test.ps1 extended).",
  "Two asset editors open simultaneously in docked tabs; layouts persist; M3 workflows unchanged.",
  "Editor shell, Slate/Tab Manager, Editor Preferences, Project Settings, Output Log, Console.", ("tooling",))

I("asset-registry", "Asset Registry, dependency graph & validation", "content-pipeline", "p0", "R2", "planned",
  "Queryable registry of all assets with metadata, tags, references/referencers, redirects and validation rules.",
  "ResourceManager tracks loaded resources, not the project's full asset set. Needed for Content Browser, cooking, AI search, refactoring.",
  "Registry scan/cache | Reference graph | Validators (naming, folders, missing refs) | Redirectors | Query API",
  "Cooking logic", ["serialization"],
  "Build on stable resource IDs (ADR 0012); incremental updates on file change.", "Reference viewer, validation results panel.",
  "Read-only registry usable in packaged builds (cooked form later).", "Large-project scan tests, rename/redirect tests, validator tests.",
  "Registry answers referencers/dependencies for every asset kind; validation runs headless.",
  "Asset Registry, Reference Viewer, Data Validation, Redirectors.")

I("content-browser", "Production Content Browser", "editor", "p1", "R2", "planned",
  "Search, filters, collections, thumbnails, previews, folder ops, bulk operations, drag/drop, migration, reference browsing.",
  "Current Content Drawer lists assets and diagnostics only.",
  "Thumbnails | Search/filter/collections | Rename/move with reference fixup | Bulk ops | Asset actions menus",
  "Specific asset editors", ["asset-registry", "editor-platform"],
  "Thumbnails use renderer offscreen path (needs render graph issue).", "This IS editor.", "None.",
  "Native GUI workflows; rename/redirect integrity tests.", "Rename a mesh and every referencing Blueprint keeps working.",
  "Content Browser, Asset Actions, Collections.")

I("import-pipeline", "Import/reimport pipeline & custom asset types", "content-pipeline", "p1", "R2", "planned",
  "Importer factory framework, reimport, import settings, derived data cache, custom asset type + editor registration.",
  "Importers are hard-coded (glTF, WAV, bitmaps). More formats/asset types are coming.",
  "Factory registry | Import settings assets | Reimport diff | Derived Data Cache | FBX decision | Texture/audio/mesh options",
  "Individual format importers beyond glTF/WAV/PNG/JPG", ["plugin-system", "asset-registry"],
  "DDC keyed by source hash + importer version; local first, shared later.", "Import dialogs, reimport actions.", "Cooked data consumption.",
  "Importer unit tests; DDC invalidation tests.", "A new asset type can be added via plugin without editing core.",
  "Import Factories, Interchange, Derived Data Cache.")

I("editor-scene-tools", "Level editor tool suite", "editor", "p1", "R2", "planned",
  "Snapping, grid, pivot, local/world space, multi-select, copy/paste, duplicate, group/prefab overrides, camera bookmarks, volume tools.",
  "Current editor has basic transform tools only.", "Snapping/grid/pivot | Copy/paste/duplicate | Multi-select edits | Prefab override UI | Viewport modes",
  "Terrain, foliage, modeling tools", ["transactions", "editor-platform"],
  "Viewport tool plugin interface for later modes.", "This IS editor.", "None.", "Native GUI tests; transaction tests.",
  "Author a non-trivial arena without hand-editing files.", "Level Editor, Viewport, Editor Modes.")

I("editor-scripting", "Editor automation & headless commandlets", "tooling", "p2", "R2", "planned",
  "Scriptable editor and headless commandlets for import, validation, bake, batch operations; scripting language decision.",
  "Required for CI, AI agent tool surface, and pipeline automation.", "Command API | Commandlet runner | Language binding decision (Python vs none)",
  "Gameplay scripting", ["plugin-system", "asset-registry"],
  "AI agent (R8) consumes this API; keep deterministic and auditable.", "Console/commands panel.", "None.", "Headless command tests.",
  "CI can import/validate/bake via commands only.", "Python Editor Scripting, Commandlets, Editor Utility Widgets.")

# ----------------------------------------------------------------------------- R3
I("gameplay-framework", "Gameplay framework core", "gameplay", "p0", "R3", "planned",
  "Game mode/state, player controller/state, pawn/character, possession, lifecycle, timers, events/delegates, spawn system.",
  "Current gameplay is Player/Combat classes bound to the sandbox; no composable framework for modes, respawn, teams, networking.",
  "Lifecycle/tick phases | Controller-pawn possession | Game mode/state/rules | Timers/events | Spawning from Blueprints",
  "Abilities, visual scripting", ["reflection", "m48-package"],
  "Design with replication in mind (ownership/authority) even before networking.", "Game mode/world settings UI.", "Deterministic fixed-step.",
  "Lifecycle tests; possession/respawn tests.", "Starter FPS rebuilt on the framework with no regression.",
  "Gameplay Framework (GameMode/GameState/Controller/Pawn/Character).")

I("input-framework", "Production input framework", "gameplay", "p1", "R3", "planned",
  "Action/context-based input, rebinding, chords/triggers/modifiers, dead zones, gamepad, hot-plug, local multiplayer assignment, debugging.",
  "SDL3 raw keyboard/mouse exists; no mapping layer.", "Input actions/contexts | Rebinding persistence | Gamepad | Debug overlay | Accessibility options",
  "Platform-specific haptics beyond SDL", [],
  "Data assets for actions/contexts.", "Input mapping editor.", "Runtime remapping.", "Simulated-device tests.",
  "Starter FPS fully rebindable incl. gamepad.", "Enhanced Input.")

I("tags-data", "Gameplay tags, data assets & data tables", "gameplay", "p1", "R3", "planned",
  "Hierarchical gameplay tags, data assets, data tables with editors and validation.",
  "Needed by abilities, AI, UI, localization and designers.", "Tag registry | Data asset types | Tabular data import/edit",
  "Ability system", ["reflection", "asset-registry"], "Tags as stable interned IDs.", "Tag manager, table editor.", "Fast lookups.",
  "Validation/migration tests.", "Weapon tuning moved to data table without code changes.", "Gameplay Tags, Data Assets, Data Tables.")

I("bp-runtime", "Visual scripting runtime", "gameplay", "p1", "R3", "planned",
  "Graph-based execution runtime: variables, events, functions, macros, interfaces, inheritance, compile pipeline, bounded VM.",
  "Current GameObjectBlueprint is a typed composition resource, NOT Unreal-style Blueprint. Designers cannot author behavior without C++.",
  "Graph IR | VM or compiled-to-native decision | Variables/events/functions | Interfaces | Component/Blueprint inheritance | Sandbox/limits",
  "Editor UI (separate issue)", ["reflection", "gameplay-framework"],
  "ADR: bytecode VM vs C++ codegen; deterministic and AI-generatable; no runtime network/provider dependency.",
  "Compile diagnostics surfaced by Blueprint Editor.", "Hot-reload safe.", "Execution semantics, limits, fuzz tests.",
  "A gameplay behavior authored purely as a graph runs in-game.", "Blueprint VM, Blueprint Compiler.")

I("bp-editor", "Blueprint graph editor", "editor", "p1", "R3", "planned",
  "Full graph editor: event/function/macro graphs, pins, node search, comments, collapse, variables, components panel, construction script.",
  "Blueprint authoring today is Inspector-only.", "Graph canvas | Node library/search | Variables/functions/macros panels | Compile diagnostics | Graph navigation",
  "Debugger, diff (next issue)", ["bp-runtime", "editor-platform", "transactions"],
  "Reuse graph-editor widget for Material, Audio, Anim, VFX, PCG, BT editors: build as shared framework first.", "This IS editor.", "None.",
  "Native GUI tests; graph serialization round-trip.", "Create, compile, run a Blueprint event graph entirely in editor.",
  "Blueprint Editor, Graph Editor framework.", ("ui",))

I("bp-debug", "Blueprint debugging, diff & profiling", "tooling", "p2", "R3", "planned",
  "Breakpoints, watches, live execution highlighting, graph diff/merge, per-graph profiling.",
  "Unreadable failures make visual scripting unusable at scale.", "Breakpoints/stepping | Watches | Diff/merge | Profiler",
  "Other graph types initially", ["bp-editor"], "VM must support instrumentation in dev builds only.", "Debug toolbar, diff view.", "Dev-build hooks.",
  "Debugger state tests; diff correctness tests.", "Step through a graph during Play; diff two versions.", "Blueprint Debugger, Blueprint Diff.")

I("abilities", "Gameplay ability, effects & attributes system", "gameplay", "p2", "R3", "planned",
  "Attributes, effects, abilities, tasks, cooldowns/costs, targeting, prediction hooks.",
  "Standardized combat/ability layer for FPS (grenades, tactical equipment, powerups).", "Attribute sets | Effects | Abilities/tasks | Cooldowns | Targeting",
  "Net prediction implementation (R9)", ["tags-data", "bp-runtime", "gameplay-framework"],
  "Design for prediction/replication now.", "Ability/effect asset editors.", "Data-driven.", "Deterministic effect stacking tests.",
  "Grenade + sprint ability built purely from data.", "Gameplay Ability System.")

I("save-system", "Save/load, checkpoints & world state", "gameplay", "p2", "R3", "planned",
  "Versioned save games, checkpoints, serializing runtime state.", "Needed for any single-player or co-op FPS.", "Save slots | Runtime state serialization | Checkpoints",
  "Cloud saves", ["serialization", "gameplay-framework"], "Built on reflection.", "Save inspector.", "Async IO later.", "Version migration tests.",
  "Save/load mid-level restores state.", "SaveGame, checkpoints.")

I("game-features", "Modular game features / plugin activation", "gameplay", "p3", "R3", "deferred",
  "Runtime activation of gameplay modules/features per game mode.", "Large teams/live games.", "Feature descriptors | Activation rules",
  "Marketplace", ["plugin-system", "gameplay-framework"], "Only after real need.", "Feature manager.", "Dynamic.", "Activation tests.", "Feature toggled per mode.",
  "Game Features plugin.")

# ----------------------------------------------------------------------------- R4
I("render-graph", "Renderer architecture: render graph, resource & shader systems", "renderer", "p0", "R4", "planned",
  "Refactor the single-file renderer (renderer.cpp ~2.6k lines) into pass-based render graph with transient resources, descriptor management, GPU memory allocator, shader compilation/cache, multithreaded recording.",
  "Every production rendering feature needs pass composition and resource lifetime management. Current renderer is a foundation only; animation updates wait for device idle.",
  "Render graph | Memory allocator (VMA decision) | Descriptor/bindless strategy | Shader permutation + cache | Async upload | Hot reload",
  "New visual features", ["m48-package"],
  "Vulkan stays behind engine interfaces; ADR required; preserve strict validation test suite.", "Shader compile diagnostics in editor.", "Frame-in-flight correctness.",
  "Existing renderer GPU tests + new pass/lifetime tests; validation clean.", "Existing scenes render identically; device-idle stalls removed from animation updates.",
  "RDG, Shader Compiler, Shader cache.")

I("pbr-materials", "PBR materials, material instances & IBL", "materials", "p1", "R4", "planned",
  "Physically based material model, parameterized material assets, instances, image-based lighting, texture sets, decals, translucency.",
  "Current material/texture is simple (ADR 0006).", "PBR BRDF | Material asset + instances | IBL/skylight | Decals | Alpha/translucent",
  "Substrate-like layering (R11)", ["render-graph", "texture-pipeline"], "Material asset must be graph-ready.", "Material instance editor and preview.", "Parameter collections.",
  "Visual reference scenes; golden images.", "PBR reference scene matches expected images.", "Material system, Material Instances.")

I("material-editor", "Material graph editor & shader compilation", "materials", "p1", "R4", "planned",
  "Node-based material editor, functions, parameters, preview, compile diagnostics, permutations.", "Artists cannot author surface behavior without code.",
  "Material graph asset | Node library | Material functions | Preview scene | Compile errors", "Layered/advanced material models",
  ["pbr-materials", "bp-editor"], "Shared graph-editor framework from Blueprint editor.", "This IS editor.", "Shader permutations managed.",
  "Graph->shader golden tests.", "Create a material graph, see it in viewport, ship in package.", "Material Editor, Material Functions.")

I("lighting-shadows", "Production dynamic lighting & shadows", "lighting", "p1", "R4", "planned",
  "Directional/point/spot/area lights, cascaded/spot/point shadows, contact shadows, volumetric fog basics, light editing tools.", "Lighting is the visual baseline of an FPS.",
  "Light types | Shadows | Clustered/tiled lighting | Volumetric fog basic", "GI, VSM-class systems (R11)", ["render-graph", "pbr-materials"],
  "Clustered forward+ vs deferred ADR.", "Light placement/preview tools.", "Quality scalability.", "Shadow correctness scenes; perf budgets.",
  "Defined scene meets frame budget on reference hardware.", "Lights, Shadow Maps, Volumetric Fog.")

I("postfx", "Post-process stack & anti-aliasing", "renderer", "p1", "R4", "planned",
  "Exposure, bloom, tonemapping, color grading/LUT, TAA, AO, SSR, motion blur, DOF, post-process volumes, custom post materials.", "Required look/feel and AA.",
  "Post stack | TAA | AO | SSR | Volumes", "Vendor upscalers (R11)", ["render-graph"], "Pass-based.", "Post volume editor.", "Scalability.", "Image regression tests.",
  "Post volumes control look at runtime.", "Post Process Volumes, TSR.")

I("mesh-pipeline", "Production mesh pipeline", "renderer", "p1", "R4", "planned",
  "GPU scene, instancing, indirect draw, LOD, mesh optimization, GPU skinning, morph targets, occlusion culling, imposters.", "CPU skinning and per-draw submission don't scale.",
  "GPU scene | Instancing | LOD generation | GPU skinning | Culling", "Virtualized geometry (R11)", ["render-graph"], "GPU skinning replaces CPU path.",
  "LOD preview.", "Culling budgets.", "Skin equivalence tests; draw-count tests.", "10k instanced objects hit budget.", "Static/Skeletal mesh rendering, LOD, ISM/HISM.")

I("texture-pipeline", "Production texture pipeline", "materials", "p1", "R4", "planned",
  "BCn/KTX2 compression, mips, cubemaps, arrays, streaming, import settings, validation.", "Current texture path is bitmap-oriented.",
  "Compression | Mips | Streaming | Cubemaps | Validation", "Virtual textures (R11)", ["import-pipeline", "render-graph"], "Streaming budget manager.",
  "Texture editor/preview.", "Streaming.", "Compression correctness; budget tests.", "Texture memory under budget in sample level.", "Texture Streaming, texture import.")

I("gpu-debug", "Renderer profiling & debug views", "tooling", "p1", "R4", "planned",
  "GPU markers, pass timings, RenderDoc workflow, visualization modes (wireframe, overdraw, buffers), memory stats.", "Needed before optimization work.",
  "Markers/timers | View modes | Capture integration", "", ["render-graph"], "Debug-only overhead.", "Viewmode menu, GPU stats panel.", "Dev builds.",
  "Marker presence tests.", "Pass timings visible in editor.", "ProfileGPU, viewmodes, RenderDoc plugin.")

# ----------------------------------------------------------------------------- R5
I("anim-runtime", "Animation graph runtime", "animation", "p1", "R5", "planned",
  "State machines, blend spaces, layered/additive blending, montages, notifies, curves, sync groups, root motion.", "M4.4 is playback + CPU skinning only.",
  "Pose graph | State machines | Blend spaces | Montages | Notifies/curves | Root motion", "Motion matching, IK", ["mesh-pipeline", "reflection"],
  "Graph evaluation bounded; multithread-friendly.", "Authoring in anim editors.", "Anim LOD.", "Deterministic pose tests.",
  "FPS arms/character locomotion driven by a graph.", "Animation Blueprint, Blend Space, Montage.")

I("anim-editors", "Animation asset editors (sequence, skeleton, preview)", "animation", "p1", "R5", "planned",
  "Timeline, curves, notifies, sync markers, skeleton/socket editor, preview scene.", "Clip inspector only today.",
  "Sequence editor | Skeleton editor | Preview | Notifies", "Graph editor", ["anim-runtime", "editor-platform"], "", "This IS editor.", "", "GUI tests.",
  "Author notifies/sockets in editor.", "Persona asset editors.")

I("anim-graph-editor", "Animation graph & state machine editor", "animation", "p1", "R5", "planned",
  "Graph UI for pose graphs, state machines, blend spaces.", "Designers/animators need visual authoring.", "State machine UI | Blend space editor | Debug preview",
  "", ["anim-runtime", "bp-editor"], "Shared graph framework.", "This IS editor.", "", "GUI tests.", "Build locomotion graph in editor.", "Animation Blueprint Editor.")

I("anim-ik", "IK, Control Rig-class procedural animation & retargeting", "animation", "p2", "R5", "planned",
  "Two-bone/FBIK, rig graph, retargeting, motion warping, procedural layers.", "Weapon/hand IK and asset reuse.", "IK solvers | Rig graph | Retargeter",
  "Facial rigs", ["anim-graph-editor"], "", "Rig/Retarget editors.", "", "Solver tests.", "Retarget a clip between two skeletons.", "Control Rig, IK Rig, IK Retargeter.")

I("anim-pipeline", "Animation compression, LOD, streaming & profiling", "animation", "p2", "R5", "planned",
  "Clip compression, anim LOD, update-rate optimization, profiling, validation.", "Memory/perf at scale.", "Compression | LOD | Profiler", "", ["anim-runtime"], "", "Anim stats panel.", "", "Error-bound tests.",
  "Compression error within tolerance.", "Animation Compression, Anim Insights.")

I("motion-matching", "Motion matching & pose search", "animation", "p3", "R5", "planned",
  "Database authoring, trajectory prediction, pose search nodes.", "AAA locomotion quality.", "Database asset | Search | Trajectory", "",
  ["anim-graph-editor", "anim-pipeline"], "", "DB editor + debugger.", "", "Determinism tests.", "Locomotion via MM in sample.", "Pose Search / Motion Matching.")

# ----------------------------------------------------------------------------- R6
I("audio-mixer", "Audio mixer, streaming & compressed formats", "audio", "p1", "R6", "planned",
  "Buses/submixes, effects, concurrency/priority, attenuation assets, streaming, Ogg/Opus, voice management.", "Foundation has 32 voices, mono PCM16, no mixer.",
  "Mixer graph | Compression/streaming | Attenuation/concurrency assets | Effects", "Procedural audio graph", ["m45-audible", "serialization"],
  "Callback must stay lock-free; miniaudio hidden.", "Mixer UI in audio editor.", "Real-time safe.", "Headless render tests.", "Mixer routing verified offline and by ear.", "Audio Mixer, Submixes, Attenuation, Concurrency.")

I("audio-editor", "Audio editor & asset tools", "audio", "p1", "R6", "planned",
  "Waveform preview, attenuation/concurrency editors, mixer view, meters, debug.", "No audio authoring besides emitter Inspector.", "Waveform | Attenuation editor | Meters | Audio debug",
  "", ["audio-mixer", "editor-platform"], "", "This IS editor.", "", "GUI tests.", "Tune an attenuation curve in-editor.", "Sound Wave/Attenuation editors, Audio Insights.")

I("audio-spatial", "Advanced spatial audio", "audio", "p2", "R6", "planned", "HRTF, occlusion/obstruction, reverb zones, Doppler.", "FPS gameplay audio clarity.",
  "HRTF | Occlusion | Reverb | Doppler", "", ["audio-mixer"], "Physics queries for occlusion.", "Audio volume tools.", "", "Spatial correctness tests.", "Wall occludes sounds.", "Spatialization, Audio Volumes.")

I("audio-graph", "Audio graph (MetaSound-class)", "audio", "p3", "R6", "planned", "Sample-accurate node-graph audio and parameter system.", "Procedural/adaptive audio.",
  "Graph runtime | Editor | Preview", "", ["audio-editor", "bp-editor"], "Own DSP runtime, no Unreal copy.", "Graph editor.", "Real-time.", "DSP golden tests.", "Procedural gunshot from graph.", "MetaSounds, Sound Cues.")

# ----------------------------------------------------------------------------- R7
I("physics-production", "Production physics layer", "physics", "p1", "R7", "planned",
  "Queries/sweeps, constraints, physics materials, character mover, async physics, debug draw, profiling.", "Jolt exists; engine wrappers minimal.",
  "Query API | Constraints | Materials | Debug | Character mover", "Destruction/vehicles", ["gameplay-framework", "reflection"], "Jolt hidden behind boundary.", "Collision authoring/debug view.", "Fixed step.",
  "Query tests; determinism checks.", "Authored constraints/materials in editor.", "Chaos Physics, Mover.")

I("ragdoll", "Ragdoll & physics asset editor", "physics", "p2", "R7", "planned", "Physics assets, ragdolls, physical animation blending.", "Hit reactions and deaths.",
  "Physics asset | Editor | Blend", "", ["physics-production", "anim-runtime"], "", "Physics Asset Editor.", "", "Stability tests.", "Ragdoll death.", "Physics Asset Editor.")

I("destruction", "Destruction & fracture", "physics", "p3", "R7", "planned", "Geometry collections, fracture authoring, fields.", "Destructible environments.", "Fracture | Runtime | Editor", "",
  ["physics-production"], "", "Fracture mode.", "", "Budget tests.", "Breakable wall.", "Chaos Destruction, Geometry Collection.")

I("vehicles", "Vehicles", "physics", "p3", "R7", "planned", "Wheeled vehicle simulation and seats.", "Some FPS modes.", "Vehicle model", "", ["physics-production", "gameplay-framework"], "", "Tuning UI.", "", "", "Drivable vehicle.", "Chaos Vehicles / Mover.")

I("fps-movement", "FPS movement suite", "gameplay", "p1", "R7", "planned",
  "Sprint, crouch, prone, slide, vault/mantle, ladder, zipline, lean, stance state, movement tuning data.", "Player is basic walk/jump.",
  "Stance system | Traversal | Data-driven tuning", "Net prediction (R9)", ["physics-production", "gameplay-framework", "anim-runtime"],
  "Built on character mover; replicable.", "Tuning in Inspector; debug draw.", "Fixed-step.", "Deterministic movement tests.", "Traversal course passes automated tests.", "Character Movement/Mover.", ("physics",))

I("fps-weapons", "FPS weapon framework", "gameplay", "p1", "R7", "planned",
  "Firearms/melee, projectiles, ballistics, penetration, recoil/spread, ADS/scopes, attachments, reload, weapon animation, camera shake, hit feedback.",
  "Combat is hitscan only.", "Hitscan+projectile | Recoil/spread | Attachments | ADS | FP animation | Hit reactions", "Netcode", ["gameplay-framework", "anim-runtime", "tags-data"],
  "Keep Combat; extend via components.", "Weapon editors.", "Deterministic.", "Ballistic tests.", "Three distinct weapons from data.", "GAS-driven weapons (sample).")

I("fps-damage-inv", "Health, damage, inventory & interaction", "gameplay", "p1", "R7", "planned", "Health/armor/shields, damage types, inventory/equipment, pickups, interaction, doors/elevators.",
  "Only minimal fall-death today.", "Damage pipeline | Inventory | Interaction", "", ["gameplay-framework", "tags-data"], "", "Inventory/item editors.", "", "Rules tests.", "Pickup/use loop.", "Gameplay framework patterns.")

I("fps-modes", "FPS game modes: teams, objectives, respawn, spectator, scoreboard", "gameplay", "p2", "R7", "planned", "Team/objective rules, respawn, scoreboard, kill feed, spectator.",
  "Needed for any competitive mode.", "Teams | Objectives | Respawn | Spectator", "Matchmaking", ["gameplay-framework", "ui-runtime"], "", "Mode editor.", "", "Rules tests.", "Deathmatch playable.", "GameMode rulesets.")

# ----------------------------------------------------------------------------- R8
I("ai-dev-core", "M5 core: agent tool interface, context, permissions, audit, rollback", "ai-development", "p1", "R8", "planned",
  "Spec M5: one reliable agent, bounded context, permissions, visible tool actions, audit logs, safe rollback. No provider runtime dependency.",
  "AI-native development is the project differentiator. Spec keeps M5 after M4.", "Tool API | Permissions | Audit | Rollback | Context bundle",
  "Autonomy/multi-agent", ["m48-package", "editor-scripting"], "Provider development-only and replaceable.", "Agent panel with review/diff/approve.", "None (dev-time only).",
  "Permission, rollback, audit tests.", "Spec M5 exit criteria.", "AI Assistant (experimental in UE 5.7).")

I("ai-dev-editor", "Editor-integrated agent: scene, asset & visual understanding", "ai-development", "p2", "R8", "planned",
  "Scene/asset search, editor control, visual verification via screenshots, change explanation.", "Beyond text/code assistance.", "Scene graph queries | Screenshot loop | Explain diffs", "",
  ["ai-dev-core", "asset-registry"], "", "Agent panel.", "", "Scripted scenario tests.", "Agent places and verifies a cover set.", "")

I("ai-dev-loops", "Autonomous task loops, architecture enforcement & reproducibility", "ai-development", "p3", "R8", "planned",
  "Plan-implement-build-test-run-inspect loops under approval gates; dependency/architecture rules; reproducible runs.", "Scale agent output safely.", "Loops | Gates | Arch rules | Replay",
  "Unreviewed autonomy", ["ai-dev-editor", "automation"], "Sandboxed; audit everything.", "Run monitor UI.", "", "Replay determinism tests.", "End-to-end verified feature with approvals.", "")

I("ai-dev-content", "AI-assisted content authoring (Blueprints, materials, VFX, animation)", "ai-development", "p3", "R8", "deferred",
  "Agent generation/modification of graph assets and data.", "Needs graph editors and runtimes first.", "Per-asset-type generators", "",
  ["ai-dev-editor", "bp-editor", "material-editor"], "Generate through same validated asset APIs as editors.", "Review UI.", "", "Validation tests.", "AI-authored Blueprint passes validation.", "")

# ----------------------------------------------------------------------------- R9
I("net-foundation", "Networking foundation (spec M6)", "networking", "p1", "R9", "planned",
  "Dedicated server, transport abstraction, sessions, connection lifecycle, authoritative state.", "Spec M6.", "Server process | Transport | Sessions | Messages",
  "Matchmaking", ["gameplay-framework", "reflection"], "Library choice reviewed (3.3).", "Net settings.", "Server build target.", "Latency/loss simulation tests.",
  "Spec M6 exit criteria.", "Networking, Dedicated Server.")

I("net-replication", "Replication framework", "networking", "p1", "R9", "planned", "Ownership, relevancy, priority, dormancy, RPCs, serialization, interpolation.",
  "Core multiplayer.", "Replication | RPC | Relevancy", "", ["net-foundation"], "Reflection drives it.", "Replication debugger.", "", "Property replication tests.", "Two clients stay consistent.", "Replication, Iris.")

I("net-prediction", "Client prediction, reconciliation & lag compensation", "networking", "p1", "R9", "planned", "Movement prediction, rollback, server-side rewind for hitscan.",
  "Competitive FPS feel.", "Prediction | Reconciliation | Lag comp", "", ["net-replication", "fps-movement"], "", "", "", "Injected-latency tests.", "Smooth at 100ms.", "Network Prediction, CMC prediction.")

I("net-online", "Online services abstraction, sessions & server ops", "networking", "p2", "R9", "planned", "Auth/session/lobby abstraction, server packaging, monitoring.",
  "Matchmaking and ops.", "Online interface | Server deployment", "Anti-cheat internals", ["net-foundation", "cook-package"], "", "", "", "", "Mock backend flow works.", "Online Subsystem / EOS.")

I("net-tools", "Network debugging, profiling & replay", "networking", "p2", "R9", "planned", "Net profiler, packet inspector, demo recording/replay, spectator.",
  "Can't ship netcode blind.", "Profiler | Replay", "", ["net-replication"], "", "Net stats panel.", "", "Replay determinism tests.", "Replay a match.", "Network Profiler, Replay system.")

I("net-scale", "Scalable replication & network physics", "networking", "p3", "R9", "planned", "Replication graph-class scaling, network physics.", "Large player counts.", "Spatial relevancy | Physics net", "",
  ["net-replication"], "", "", "", "Soak tests.", "64 clients on soak.", "Replication Graph, Iris, Network Physics.")

# ----------------------------------------------------------------------------- R10
I("world-streaming", "World model, streaming & large world coordinates", "world", "p2", "R10", "planned",
  "Level/sub-level streaming, streaming sources, large coordinates strategy, save/load of world state.", "Scene is a single in-memory file.", "Streaming | Origin/LWC | Level instances",
  "Open-world tools", ["serialization", "render-graph"], "ADR on double vs rebasing.", "Streaming visualization.", "Async load.", "Streaming tests.", "Two streamed cells.", "Level Streaming, LWC, Level Instances.")

I("world-partition", "World Partition-class system, data layers & one-file-per-actor", "world", "p2", "R10", "planned", "Grid cells, data layers, external per-entity files, builders.",
  "Open worlds and team workflows.", "Partition | Data layers | OFPA", "", ["world-streaming"], "", "Partition editor.", "", "Scale tests.", "10km test world edits cleanly.", "World Partition, Data Layers, OFPA.")

I("hlod", "HLOD & scalable world rendering", "world", "p3", "R10", "planned", "Hierarchical LOD generation and runtime.", "Open-world performance.", "HLOD builders", "", ["world-partition", "mesh-pipeline"], "", "", "", "", "Far-view budget met.", "HLOD.")

I("landscape", "Landscape / terrain system & tools", "world", "p2", "R10", "planned", "Heightfield terrain, sculpt/paint layers, collision, LOD, streaming, splines.", "Outdoor FPS maps.", "Terrain | Tools | Materials",
  "Procedural generation", ["world-streaming", "material-editor"], "", "Terrain mode.", "", "", "Sculpt+paint+play.", "Landscape.")

I("foliage-water-sky", "Foliage, water, spline systems & atmosphere/weather", "world", "p3", "R10", "planned", "Foliage painting, water bodies, roads/rivers, sky atmosphere, clouds, time of day.",
  "World dressing.", "Foliage | Water | Sky", "", ["landscape", "lighting-shadows"], "", "Painting tools.", "", "", "Outdoor sample scene.", "Foliage, Water, Sky Atmosphere.")

I("geometry-tools", "Geometry & modeling tools", "editor", "p3", "R10", "deferred", "In-editor mesh edit/blockout.", "Level blockout.", "Brush/mesh edit", "", ["editor-scene-tools"], "", "Modeling mode.", "", "", "Blockout tools.", "Modeling Mode, Geometry Script.")

# ----------------------------------------------------------------------------- R11
I("gi", "Dynamic global illumination & reflections (Lumen-class)", "lighting", "p3", "R11", "planned", "Own GI+reflection solution; choose hardware vs software tracing.", "AAA lighting.", "GI | Reflections", "",
  ["lighting-shadows", "render-graph"], "Research ADR first.", "Quality/debug viewmodes.", "", "", "Dynamic-light interior converges.", "Lumen.")

I("virtual-geometry", "Virtualized geometry (Nanite-class)", "renderer", "p3", "R11", "planned", "Meshlets, cluster culling, streaming.", "Detail at scale.", "Cluster builder | Runtime", "",
  ["mesh-pipeline", "texture-pipeline"], "", "Import options/viz.", "", "", "Million-tri scene in budget.", "Nanite.")

I("vt-upscale", "Virtual textures, runtime VT & upscalers", "renderer", "p3", "R11", "planned", "Virtual/runtime virtual textures, vendor upscalers integration.", "Terrain/memory.", "VT | Upscalers", "",
  ["texture-pipeline", "postfx"], "", "", "", "", "VT sample.", "Virtual Textures, DLSS/FSR/XeSS.")

I("adv-materials", "Advanced shading (layered, hair, cloth, SSS)", "materials", "p3", "R11", "planned", "Layered material framework and advanced BRDFs.", "Character quality.", "Layering | Hair | Cloth | SSS", "",
  ["material-editor"], "", "", "", "", "Reference character.", "Substrate.")

I("ray-tracing", "Hardware ray tracing & path-traced reference", "lighting", "p4", "R11", "optional", "Optional RT features and offline reference.", "Quality reference.", "RT shadows/reflections", "",
  ["gi"], "", "", "", "", "", "Hardware RT, Path Tracer.")

# ----------------------------------------------------------------------------- R12
I("vfx-runtime", "Particle/VFX runtime (Niagara-class)", "vfx", "p2", "R12", "planned", "CPU/GPU emitters, modules, parameters, collision, ribbons, mesh/sprite/light emitters.", "No VFX exists.",
  "Emitter model | GPU sim | Pooling", "", ["render-graph", "reflection"], "", "", "", "", "Muzzle flash + impacts.", "Niagara.")

I("vfx-editor", "VFX editor", "vfx", "p2", "R12", "planned", "Emitter/system graph editor, preview, debugging.", "Authoring.", "Editor", "", ["vfx-runtime", "bp-editor"], "", "This IS editor.", "", "", "", "Niagara Editor.")

I("pcg", "Procedural content generation framework & editor", "pcg", "p3", "R12", "planned", "Point/attribute graph, spawners, splines, runtime/hierarchical gen, caching.", "Scale content creation.", "Runtime | Editor", "",
  ["world-partition", "bp-editor"], "", "", "", "", "Scatter forest.", "PCG (production in UE 5.7).")

I("sequencer", "Sequencer-class cinematics & movie rendering", "cinematics", "p2", "R12", "planned", "Timeline/tracks/camera/shots/bindings; offline render queue.", "Cutscenes, trailers.",
  "Sequence runtime | Editor | Render queue", "", ["anim-runtime", "audio-mixer", "bp-runtime"], "", "Sequencer editor.", "", "", "Cutscene plays.", "Sequencer, Movie Render Queue.")

I("ui-runtime", "Runtime UI framework (UMG/Common UI-class)", "ui", "p1", "R12", "planned", "Widget system, layout, styling, focus/gamepad nav, binding, localization, accessibility.",
  "HUD is hard-coded renderer text.", "Widgets | Layout | Navigation | Binding", "", ["input-framework", "render-graph"], "", "", "", "", "Menus + HUD on framework.", "UMG, Common UI.", ("accessibility",))

I("ui-editor", "UI designer", "ui", "p2", "R12", "planned", "Visual widget editor, anchors, styles, animation.", "UI authoring.", "Editor", "", ["ui-runtime", "editor-platform"], "", "This IS editor.", "", "", "", "UMG Designer.")

# ----------------------------------------------------------------------------- R13
I("nav-advanced", "Advanced navigation (dynamic, multi-agent, links, streaming)", "navigation", "p2", "R13", "planned", "Dynamic nav, agent sizes, areas/costs, links, streaming, crowd avoidance, editor tools.",
  "Beyond M4.6.", "Dynamic rebuild | Links | Areas", "", ["m46-nav", "world-streaming"], "", "Nav tools.", "", "", "", "Navigation System.")

I("ai-perception-bt", "AI perception, behavior trees & blackboards (with editors)", "ai", "p2", "R13", "planned", "Perception senses, BT runtime/editor, blackboard, debugger.",
  "Scale beyond explicit bot state.", "Perception | BT | Blackboard | Editors", "", ["m47-bots", "bp-editor"], "", "BT/BB editors.", "", "", "", "AI Perception, Behavior Trees.")

I("ai-statetree-eqs", "State Tree, EQS, Smart Objects, cover & tactics", "ai", "p2", "R13", "planned", "State Tree, queries, smart objects, cover, squads.", "Modern AI authoring.", "All", "", ["ai-perception-bt"], "", "Editors.", "", "", "", "State Tree, EQS, Smart Objects.")

I("ai-crowd-mass", "Large-scale agents / crowd simulation (Mass-class)", "ai", "p3", "R13", "deferred", "Data-oriented crowd framework.", "Optional for FPS.", "Entity framework", "", ["nav-advanced"], "", "", "", "", "", "Mass Entity.")

# ----------------------------------------------------------------------------- R14
I("cook-package", "Cooking, packaging & build targets", "content-pipeline", "p1", "R14", "planned", "Cooked asset formats, archives, shader cooking, Editor/Game/Server targets, Debug/Dev/Shipping configs.",
  "Beyond M4.8.", "Cook | Pak | Targets", "", ["m48-package", "asset-registry"], "", "Cook UI.", "", "", "Shipping build of sample.", "Cooking, Pak, Project Launcher.")

I("patch-dlc", "Patching, chunking & DLC", "content-pipeline", "p3", "R14", "deferred", "Delta patches, chunk assignment, optional content.", "Live game.", "Patch | Chunk", "", ["cook-package"], "", "", "", "", "", "Patching, Chunk, DLC.")

I("profiler", "Production profiler & trace system", "tooling", "p1", "R14", "planned", "CPU/GPU/memory/IO traces and viewer integration.", "Performance requirement.", "Trace | Viewer", "", ["editor-platform", "gpu-debug"],
  "", "Profiler panels.", "", "", "", "Unreal Insights.")

I("automation", "Automation & testing framework", "tooling", "p1", "R14", "planned", "Functional, GPU/screenshot/golden, perf, soak tests; CI matrix; headless.", "Quality gate for every system.", "Runner | Golden images | Perf budgets",
  "", [], "", "", "", "", "CI runs full matrix.", "Automation System, Functional Tests.")

I("crash-diag", "Crash reporting, symbols & diagnostics", "tooling", "p2", "R14", "planned", "Minidumps, symbol server, opt-in reports.", "Production readiness.", "Crash handler", "", ["cook-package"], "", "", "", "", "", "Crash Reporter.")

I("source-control", "Source control & collaboration tooling", "collaboration", "p2", "R14", "planned", "Git/LFS and Perforce-compatible workflows, asset locking, graph/scene diff.", "Teams.", "SCM", "", ["serialization", "bp-debug"], "", "SCM panel.", "", "", "", "Source Control.")

I("localization-a11y", "Localization & accessibility", "localization", "p2", "R14", "planned", "String tables, text/audio localization, subtitles, RTL/fonts, color/UI scaling/remapping.", "Shipping requirement.", "Pipeline", "",
  ["ui-runtime", "input-framework"], "", "Localization dashboard.", "", "", "", "Localization Dashboard.", ("accessibility",))

# ----------------------------------------------------------------------------- R15
I("platforms", "Platform abstraction: Linux, Steam Deck, macOS", "platform", "p3", "R15", "deferred", "Platform layer readiness and non-Windows ports.", "Reach.", "Linux first", "Proprietary consoles",
  ["render-graph", "cook-package"], "Console support requires SDK/NDA access: architecture readiness only.", "", "", "", "", "Platform support.")

I("mobile-console", "Mobile & console readiness", "platform", "p4", "R15", "deferred", "Mobile renderer path and console architecture readiness.", "Optional.", "Architecture", "SDK-bound work",
  ["platforms"], "", "", "", "", "", "Mobile/Console targets.")

I("xr", "XR / VR / AR (OpenXR)", "platform", "p4", "R15", "optional", "OpenXR, stereo, hands, XR UI.", "Optional.", "OpenXR", "", ["render-graph", "input-framework"], "", "", "", "", "", "OpenXR.")

I("virtual-production", "Virtual production & specialized (nDisplay, Live Link, DMX, media)", "tooling", "p4", "R15", "optional",
  "Specialized broadcast/virtual production capabilities as plugins.", "Unreal parity breadth.", "Plugins", "FPS priority", ["plugin-system", "sequencer"], "", "", "", "", "", "nDisplay, Live Link, DMX, Media Framework.")
