# FPS ENGINE
## Product Scope, Technical Architecture & AI Implementation Contract

**Document type:** Normative product and engineering specification  
**Version:** 1.1
**Date:** 6 October 2026
**Audience:** AI coding agents, technical contributors, project owner, future engine users  
**Status:** Revised roadmap; authoritative source of truth

---

# 0. How to use this document

This document is the authoritative scope and implementation contract for the project. Any AI agent working in the repository must read it before planning or changing code.

The purpose is to eliminate avoidable ambiguity. When a decision is explicitly made here, do not reopen it without concrete evidence that it is technically impossible, unsafe, incompatible with a dependency, or materially harmful. When something is intentionally deferred, do not implement it early merely because it is interesting.

If a requirement cannot be completed exactly as written, the agent must:
1. explain the blocking constraint;
2. identify the smallest compatible alternative;
3. describe the trade-off;
4. update the relevant decision record only after approval;
5. keep the build and existing acceptance tests passing.

**Do not interpret this document as a request to implement every future feature in one change.** It defines the destination and the sequence. Work must proceed in small, testable vertical slices.

## Requirement language

- **MUST / MUST NOT:** mandatory requirement.
- **SHOULD / SHOULD NOT:** default expectation; deviations require a written rationale.
- **MAY:** optional capability.
- **Acceptance criterion:** an observable condition that can be tested.
- **Vertical slice:** a complete, working capability across all layers it needs, rather than a disconnected subsystem stub.

---

# 1. Executive summary

We are building a **dedicated, AI-first game engine optimized for first-person shooters (FPS)**. It should let a beginner use AI agents to create and extend a playable FPS while preserving a technical path toward sophisticated, high-fidelity, competitive games.

The engine is not a game-specific clone of Counter-Strike, Battlefield, or Call of Duty, and it is not initially expected to match the full feature set, art production, infrastructure, or polish of those games. Those titles are quality and capability benchmarks. The product's long-term objective is to support comparable *categories* of capability: responsive first-person controls, configurable combat, high-quality rendering, advanced animation, large environments, robust multiplayer, tooling, performance profiling, and production builds.

The project will own its engine architecture, runtime, FPS-focused gameplay framework, editor workflows, asset pipeline integration, and AI development experience. It will **reuse mature libraries** for appropriate low-level concerns rather than reinventing windowing, physics, audio, file formats, and every GPU primitive.

The core product differentiator is not simply “AI chat in an editor.” It is a controlled development loop:

**Describe → clarify/plan → propose changes → implement → build → test → preview → review → accept or revert.**

AI agents must work inside explicit interfaces, project conventions, tests, permissions, and rollback mechanisms. The engine must remain usable when model providers are unavailable.

## 1.1 Product principles

1. **Playable before impressive:** build a functioning FPS loop before advanced rendering.
2. **Vertical slices over scaffolding:** avoid empty modules, fake implementations, and interfaces with no working consumer.
3. **AI-first, not AI-dependent:** AI accelerates creation but is never required for runtime gameplay.
4. **Beginner-friendly, not beginner-limited:** guided workflows should expose advanced controls and native code when needed.
5. **Own the product layer; reuse commodity infrastructure:** own engine architecture and workflow, reuse reliable libraries.
6. **Measure before optimizing:** define frame-time, memory, load-time, and networking budgets before making performance claims.
7. **Networking-aware from the beginning:** gameplay state and time must be designed so server authority can be introduced without a total rewrite.
8. **Deterministic where useful, observable everywhere:** reproducible tests, logs, debug views, and explicit state transitions.
9. **Modular without overengineering:** modules exist to isolate real responsibilities, not to create layers for their own sake.
10. **No silent destructive automation:** AI changes are reviewable, testable, and revertible.

---

# 2. Scope and boundaries

## 2.1 In scope

The product will progressively include:

- a native desktop engine runtime;
- an FPS-oriented gameplay framework;
- a renderer and rendering resource system;
- a physics/collision integration;
- input, timing, events, logging, and configuration;
- scene/entity/component management;
- asset import and resource lifecycle;
- a developer/editor UI;
- FPS weapons, health, damage, respawn, and test targets;
- bots and navigation in later phases;
- multiplayer transport, authoritative simulation, replication, prediction, interpolation, and lag compensation in later phases;
- animation, audio, particles, environment tools, profiling, packaging, and production-oriented workflows;
- an AI-assisted development layer that can inspect the repository, plan changes, edit files, run tools/tests, and present diffs;
- tutorials, example projects, diagnostics, and documentation.

## 2.2 Explicitly out of scope for the initial milestone

Do NOT attempt to build these in the first milestone:

- AAA photorealism;
- a complete proprietary physics engine;
- a custom GPU driver or graphics API;
- a complete commercial multiplayer backend;
- matchmaking at global scale;
- anti-cheat technology capable of guaranteeing prevention of all cheating;
- a complete visual scripting language;
- a general-purpose engine optimized equally for every genre;
- a full animation authoring package;
- a proprietary 3D modeling application;
- a complete destruction simulation;
- massive open worlds;
- an asset marketplace;
- consoles or mobile support;
- automatic generation of an entire AAA game from one prompt;
- autonomous AI changes to protected systems without review.

These may be considered after the relevant foundations work. They are not implied by the long-term ambition.

## 2.3 Target users

**Primary:** a beginner or small team using AI coding agents to create an FPS without needing to be an expert in every engine subsystem.

**Secondary:** technically experienced developers who need code access, profiling, configurable systems, and the ability to extend the runtime.

**Initial platform:** Windows x64 desktop. Architecture and build choices should avoid unnecessary Windows-only assumptions, but Linux support is not a release blocker for the first milestone.

**Initial project type:** a local, single-player FPS sandbox. Multiplayer is a planned architectural capability, not part of the first playable acceptance test.

---

# 3. Definitive technical decisions

These are the initial default decisions. An agent must not substitute a technology merely because it is more familiar.

| Concern | Decision | Rationale / boundary |
|---|---|---|
| Core runtime language | C++20 as baseline | Broad tooling/library support and modern native systems programming. C++23 features may be used only if supported by the selected compiler/toolchain and CI. |
| Build system | CMake + Ninja | Reproducible native builds, explicit targets and dependency integration. |
| Initial compiler | MSVC on Windows; keep Clang compatibility in view | Windows-first, mainstream toolchain. CI should validate the chosen compiler version. |
| Window/input/platform | SDL3 | Window, input, controller, timing and platform boundary. |
| Renderer API | Vulkan behind an internal renderer interface | Explicit modern graphics API. Keep gameplay code independent of Vulkan types. |
| Physics | Jolt Physics integration | Reuse a mature physics implementation; do not write a physics solver in the first phases. |
| Entity/component system | EnTT initially, unless a small proof-of-concept demonstrates a blocking mismatch | Avoid building an ECS before gameplay requires it. |
| Editor UI | Dear ImGui for initial developer/editor tooling | Fast iteration and native integration. It is not the final word on visual polish. |
| Asset interchange | glTF 2.0/GLB for meshes/material inputs; common image/audio formats via dedicated importers | Prefer documented formats and an engine-owned runtime representation. |
| Serialization | Versioned engine-owned project/scene format; JSON for readable metadata where appropriate | Never serialize raw C++ object memory or unstable pointers. |
| Logging | Structured logging through a small engine-owned facade and a maintained library | Logs must be searchable and usable in automated tests. |
| Unit/integration tests | CTest plus focused test executables and scripted integration tests | Every subsystem needs observable acceptance criteria. |
| Version control | Git | Small changes, branches where useful, diffs, tags, and rollback. |
| AI coding workflow | Repository-aware coding agent, provider-agnostic where possible | The agent is a development tool, not a runtime dependency. |
| Runtime AI | Optional, isolated service/interface; disabled by default | The game and editor must work without model credentials or network access. |
| CI | Automated configure, compile, unit tests, formatting/lint checks, artifact collection | A feature is not done merely because code was generated. |

## 3.1 Dependency policy

Before adding a dependency, the agent must document:
- what capability it supplies;
- license and redistribution implications;
- supported platforms and compiler versions;
- maintenance/health signals where available;
- binary-size and build-time implications;
- whether an existing dependency already solves the problem;
- how it will be tested and upgraded.

Do not copy substantial third-party code into the repository without reviewing its license and provenance. Pin dependency versions or commits and make the resolution reproducible. Avoid “download latest at build time” behavior.

## 3.2 Renderer boundary

Gameplay systems must not directly call Vulkan. They use engine-facing interfaces such as rendering resources, mesh/material handles, cameras, and render submission commands. The renderer implementation translates those abstractions to Vulkan.

The abstraction must be thin and justified. Do not design a universal multi-backend graphics framework before a second backend is actually required. The initial implementation uses Vulkan; a future backend is possible but not promised.

## 3.3 Networking boundary

Even before multiplayer is implemented:
- gameplay state must have clear ownership;
- time-step handling must be explicit;
- input and simulation must not depend on render-frame frequency;
- gameplay actions should be representable as commands/events;
- persistent state must not rely on raw pointer identity;
- systems should distinguish local presentation from authoritative gameplay state.

Do not claim that these decisions alone make the engine network-ready. They reduce avoidable rework; real networking still requires dedicated design and testing.

---

# 4. Product architecture

## 4.1 Logical layers

The engine should be organized into the following layers:

1. **Platform layer:** operating system boundary, window, input, timing, filesystem path services.
2. **Core layer:** application lifecycle, logging, assertions, events, configuration, identifiers, diagnostics.
3. **Resource layer:** asset references, import, cache, loading state, resource lifetime, version metadata.
4. **World layer:** scenes, entities, transforms, components, hierarchy, world lifecycle.
5. **Subsystem layer:** renderer, physics, audio, animation, navigation, networking.
6. **Gameplay layer:** FPS controller, weapons, damage, health, objectives, bots and game modes.
7. **Tools/editor layer:** viewport, hierarchy, inspector, asset browser, settings, logs, profiling.
8. **AI development layer:** project context, task planning, tool permissions, patch review, build/test execution, rollback.
9. **Packaging layer:** project build, runtime packaging, asset cooking, versioning, crash/log collection.

Dependencies should generally flow downward. Core must not depend on gameplay. Gameplay can depend on engine interfaces, but should not depend on editor-only code. The editor can use engine and tooling APIs. AI orchestration must not be required by the runtime.

## 4.2 Runtime lifecycle

The application lifecycle must be explicit and testable:

1. Parse command-line arguments.
2. Load configuration and select log destinations.
3. Initialize platform services.
4. Create window and graphics context/device.
5. Initialize core engine services.
6. Load project and required assets.
7. Create/load the active scene.
8. Initialize gameplay systems.
9. Enter the main loop.
10. On exit, stop gameplay and background work safely.
11. Release scene/resource references.
12. Shut down subsystems in reverse dependency order.
13. Flush logs and exit with a meaningful status code.

Initialization failures must identify the failing subsystem and clean up already-created resources. Do not continue with partially initialized critical services.

## 4.3 Main loop and timing

Use a fixed-step or fixed-accumulator simulation for physics/gameplay where required, with rendering decoupled from the simulation rate.

Requirements:
- track real frame delta;
- clamp pathological delta after debugger pauses or window stalls;
- accumulate time for fixed simulation ticks;
- define a maximum number of catch-up steps to avoid a spiral of death;
- interpolate presentation state when useful;
- process input consistently;
- record frame time and simulation time separately;
- expose fixed-step settings for tests and diagnostics;
- never assume a particular refresh rate.

Initial target values are provisional, not performance guarantees:
- target rendering: 60 FPS on the reference test scene;
- simulation: initially 60 Hz where appropriate;
- later competitive server simulation: evaluate 60/64/128 Hz with actual profiling and networking tests;
- performance budgets must be measured on declared hardware.

## 4.4 Error handling and observability

Every major subsystem needs:
- structured logs;
- clear initialization/shutdown errors;
- useful assertions for programmer errors;
- runtime validation for external input and assets;
- debug state visible to the developer;
- tests for expected failure paths.

Do not swallow errors or emit only “something went wrong.” Errors should name the operation, resource/system, and recoverable next action when possible. Do not expose secrets, credentials, or sensitive local paths in uploaded telemetry.

---

# 5. Repository structure and ownership

The following is the intended logical layout. Create directories as implementation requires; do not fill the repository with empty stubs.

```text
fps-engine/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── CONTRIBUTING.md
├── LICENSES.md
├── .editorconfig
├── .clang-format
├── cmake/
│   ├── Dependencies.cmake
│   ├── CompilerWarnings.cmake
│   └── BuildOptions.cmake
├── engine/
│   ├── core/
│   ├── platform/
│   ├── renderer/
│   ├── resources/
│   ├── scene/
│   ├── physics/
│   ├── audio/
│   ├── animation/
│   ├── navigation/
│   └── networking/
├── gameplay/
│   ├── fps/
│   ├── weapons/
│   ├── combat/
│   ├── bots/
│   └── modes/
├── editor/
│   ├── app/
│   ├── viewport/
│   ├── hierarchy/
│   ├── inspector/
│   ├── assets/
│   ├── diagnostics/
│   └── ai/
├── tools/
│   ├── asset-importer/
│   ├── project-validator/
│   └── packaging/
├── projects/
│   └── fps-sandbox/
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── fixtures/
│   └── performance/
├── docs/
│   ├── architecture/
│   ├── decisions/
│   ├── tutorials/
│   └── agent/
└── scripts/
```

## 5.1 Module rules

- Each module exposes a small public API and keeps implementation details private.
- Prefer forward declarations and narrow headers to reduce compile times.
- Avoid circular dependencies.
- Avoid a single giant `Engine` class that owns every subsystem's internals.
- Do not pass raw pointers to objects whose lifetime is not guaranteed.
- Use stable handles/IDs for assets and cross-system references.
- No gameplay code should depend on editor widgets.
- No engine core code should depend on a specific AI provider.
- Do not introduce a plugin ABI until dynamic plugins are genuinely needed.
- Public interfaces need comments explaining invariants and ownership, not redundant comments that restate names.

## 5.2 Naming and code style

Use consistent C++ naming:
- types: `PascalCase`;
- functions and variables: `camelCase`;
- constants: follow one repository-wide convention;
- filenames: consistent lowercase/kebab-case or project-selected style;
- namespaces: lowercase, organized by module.

The repository's formatter and compiler warning policy are authoritative. Do not mix multiple styles in the same module.

---

# 6. Core engine systems

## 6.1 Core/application

Responsibilities:
- application lifecycle;
- subsystem registration and initialization order;
- configuration;
- structured logging;
- event/message primitives where justified;
- timing and diagnostics;
- error propagation;
- command-line options.

Acceptance:
- startup and shutdown are repeatable;
- missing/invalid configuration produces a useful message;
- initialization failure exits cleanly;
- a test can initialize and shut down core without creating a game scene;
- no hidden global initialization order is required.

## 6.2 Platform/input

Responsibilities:
- create/close a native window;
- keyboard, mouse and controller events;
- mouse capture and relative mouse motion;
- window resize/focus/minimize handling;
- platform timing;
- clipboard or dialogs only when needed by actual tools.

Input must be abstracted into actions (move, look, jump, sprint, fire, reload) and bindings rather than hard-coded directly into weapon/controller logic. Support rebinding later; first milestone needs a small configurable binding map.

Acceptance:
- mouse capture can be toggled safely;
- focus loss does not leave input in a stuck state;
- frame timing is monotonic;
- input can be simulated in tests where possible;
- no raw platform event types leak into gameplay APIs.

## 6.3 Rendering

### Initial rendering scope
1. Device and swapchain initialization.
2. Render loop and frame synchronization.
3. Vertex/index buffers.
4. Mesh draw submission.
5. Camera matrices and transforms.
6. Depth testing.
7. Basic material/shader system.
8. Texture loading.
9. Basic directional light and ambient contribution.
10. Simple shadow support after the base pipeline is stable.
11. Debug lines, wireframes, axes and bounding boxes.
12. Resize and minimized-window handling.
13. GPU resource lifetime and validation messages.
14. Frame-time and draw-call counters.

### Renderer constraints
- no Vulkan types in gameplay APIs;
- no per-frame GPU allocations without an explicit reason;
- do not block the main thread on shader/asset compilation if avoidable;
- GPU resource destruction must respect in-flight work;
- shader compilation errors must be visible and actionable;
- handle unsupported hardware/API capabilities gracefully;
- do not claim the renderer supports a feature before a working scene demonstrates it.

### Deferred rendering features
Physically based material refinements, cascaded shadows, screen-space effects, temporal anti-aliasing, upscalers, GPU-driven rendering, advanced indirect lighting, virtualized geometry, volumetrics, ray tracing, large-world streaming and destruction. Introduce them one at a time after profiling demonstrates the need and the renderer's base contracts are stable.

### Acceptance
- a scene with a camera, a floor, multiple meshes, and a directional light renders;
- depth ordering is correct;
- window resize does not corrupt the image or crash;
- shader/asset failures produce logs;
- debug geometry can be toggled;
- the renderer can shut down and recreate cleanly in tests where supported.

## 6.4 Resource and asset system

Separate source assets from runtime-ready assets.

Source assets may include GLB/glTF, textures, audio files, and source metadata. Imported runtime resources should use engine-owned handles and validated formats. The importer must not assume arbitrary user files are valid.

Requirements:
- stable resource IDs;
- path normalization and project-root restrictions;
- import status and error reporting;
- dependency tracking (e.g., a material depends on textures);
- cache invalidation when source assets change;
- versioned import metadata;
- loading/unloading lifecycle;
- no dangling pointers when resources reload;
- clear distinction between missing, loading, ready, and failed resources.

The current M3 Content Drawer and importers are the base for **M4.1 Resource / Content
Foundation**; they do not by themselves satisfy the stable engine-owned resource model. M4.1
establishes stable resource IDs and references, source-versus-imported identity, dependency
tracking, state transitions, cache invalidation, and reload semantics behind engine-owned APIs.
Path validation remains project-root confined. Reload must either preserve reference identity or
make invalidation explicit to consumers. Implement synchronous loading/reload first; do not build
large asynchronous streaming infrastructure in M4.

Initial scope can load assets synchronously during project startup. Asynchronous streaming is a later feature, but the API should not make it impossible.

Acceptance:
- import a sample mesh and texture;
- display a useful error for an invalid file;
- repeated references do not create uncontrolled duplicate copies;
- missing assets are identifiable in the editor;
- resource references remain valid or explicitly become invalid after unload/reload.

## 6.5 Scene/world and entities

Use an entity/component architecture suitable for many objects without requiring every object to inherit from a deep class hierarchy.

Initial components:
- Transform;
- Camera;
- StaticMeshRenderer;
- Collider/physics body reference;
- PlayerController;
- Health;
- Damageable/target marker;
- Weapon/weapon configuration reference.

Requirements:
- stable entity IDs within a scene;
- parent/child transforms only when needed and with clear cycle prevention;
- local and world transforms;
- scene creation, destruction, save and load;
- component validation;
- serialization versioning;
- editor/runtime boundary;
- no serialization of memory addresses.

Acceptance:
- create a scene, add/remove entities, save it, reload it, and confirm values;
- invalid component data fails with an actionable error;
- transform changes update dependent rendering/physics state;
- deleting an entity safely removes its registered references.

## 6.6 Physics integration

Integrate Jolt Physics rather than writing a custom solver.

Initial needs:
- static collision geometry;
- capsule or equivalent player collision;
- gravity;
- raycasts for hitscan;
- collision layers/filters;
- debug visualization;
- stable conversion between engine and physics coordinates/units.

Choose one world unit convention and document it. Prefer meters as the conceptual unit. Make coordinate handedness, up axis, angle units, and matrix conventions explicit in the architecture docs.

Acceptance:
- player cannot walk through the test floor/walls;
- gravity and jumping behave consistently;
- raycasts hit the expected target and respect collision filters;
- physics simulation uses controlled stepping;
- debug collision shapes are visible.

## 6.7 Audio

Do not block the first playable slice on a full audio engine. M4.5 adds a minimal working audio
path using a maintained library behind an engine-owned interface. Keep the library types private;
the existing sandbox must continue to work when audio is unavailable or disabled.

M4.5 capabilities:
- sound effect playback;
- listener attached to the active camera/player;
- spatial attenuation;
- explicit play/stop for a source;
- sound resources flowing through the M4.1 resource model.

The first slice does not require a production mixer, streaming, voice prioritization, or advanced
effects. Firing/reloading must have a real consumer when connected; hooks without audible playback do
not count as the M4 audio slice.

## 6.8 Animation

M4.4 establishes a bounded skeletal-animation proof of concept through the actual resource, editor,
and runtime paths. Its initial capabilities are:
- skeletal mesh import;
- validated skeleton and skinning data;
- animation clip loading and playback on an instantiated scene entity;
- one basic blend or state transition only where needed by the working proof of concept.

This is not a full animation authoring package. Advanced graphs, blend spaces, additive layers,
root-motion authoring, first-person arms packages, and network animation policy remain later work.
Do not add placeholder animation APIs without a loaded asset and visible runtime consumer.

---

# 7. FPS gameplay framework

## 7.1 Player controller

Initial controller features:
- first-person camera;
- mouse look with configurable sensitivity and inversion;
- movement on horizontal axes;
- acceleration/deceleration policy;
- jump;
- gravity;
- collision;
- sprint;
- optional crouch only after standing movement is stable;
- configurable movement speed and jump strength;
- reset/restart behavior;
- debug view of velocity and grounded state.

Avoid hard-coded values scattered across source files. Put tuning values in validated configuration/data assets. Distinguish input intent, movement simulation, camera presentation, and physics interaction.

Acceptance:
- player moves relative to camera yaw;
- mouse look remains stable at different render frame rates;
- player cannot jump indefinitely while airborne;
- focus loss does not cause uncontrolled movement;
- settings can be changed without recompiling gameplay code;
- automated tests cover grounded/jumping/airborne transitions where practical.

## 7.2 Weapons

Initial weapon is a hitscan test rifle. The architecture must allow additional weapon types later.

Data/config fields may include:
- display name and stable weapon ID;
- fire mode;
- damage;
- rounds per minute or fire interval;
- magazine capacity;
- reserve ammunition;
- reload duration;
- range;
- spread parameters;
- recoil parameters;
- projectile/hitscan mode;
- damage falloff policy;
- animation/audio/VFX references.

Requirements:
- firing cadence is enforced by simulation time, not render frames;
- empty magazine prevents firing;
- reload state is explicit;
- firing/reloading can be tested without rendering;
- weapon state does not own the entire player lifecycle;
- future server authority can validate shots;
- cosmetic effects can be predicted locally without granting authoritative damage.

M4.2 formalizes reusable game-object composition through a validated, engine-owned
`GameObjectBlueprint` and strongly typed components. The current weapon variation is a
`WeaponComponent` within that composition; `WeaponSystem`/`Combat` remains responsible for behavior.
The existing version-1 `weapon.cfg` may remain as a migration adapter, but is not a parallel runtime
definition model. The system must support a tested gameplay variation from data without recompiling
gameplay code. Do not introduce arbitrary configuration, reflection-heavy schemas or a second asset
registry.

Acceptance:
- holding fire respects configured cadence;
- ammunition decreases exactly as expected;
- reload restores the correct number of rounds;
- invalid configurations are rejected or defaulted with a warning;
- firing at a target applies damage once per valid hit.

## 7.3 Damage, health and targets

Initial targets are stationary debug objects with visible health/damage feedback.

Requirements:
- damage event includes source/instigator where known, amount, and hit context;
- health has explicit alive/dead state;
- death/disable behavior is idempotent;
- hit results distinguish misses, world collision and damageable targets;
- headshot zones are deferred until reliable hitbox support exists;
- authoritative damage ownership is designed before multiplayer release.

Acceptance:
- hit target, reduce health, mark destroyed/dead at zero;
- no negative-health bugs from repeated death handling;
- firing through a wall does not damage a target behind it;
- collision filtering prevents hits on irrelevant objects.

## 7.4 HUD and debug display

Initial UI:
- crosshair;
- ammo count;
- target hit feedback;
- simple health indicator if player damage exists;
- FPS/frame-time display;
- debug console/log view or accessible log file.

HUD must read game state through clear interfaces and must not become the owner of gameplay state.

## 7.5 Bots, navigation and game modes

M4.6 establishes a navigation representation, generation or loading path, path queries, path
following, and debug visualization for the sandbox. Prefer a maintained navigation dependency when
one fits; review and pin it under the dependency policy rather than writing a custom pathfinding
algorithm for ownership.

M4.7 uses that path for a first real FPS bot with simple state/decision logic, line-of-sight
perception, configurable reaction time and aim error, weapon use, and existing health/damage
integration. The bot must not receive privileged information unless explicitly configured. This is
a testable gameplay foundation, not a claim of human-like behavior.

Objectives, round lifecycle, team assignment, spawn selection, sophisticated behavior trees, and
advanced crowd navigation remain later work.

Bots must not use privileged information unless that is an explicitly configured behavior. Difficulty should be adjustable without editing code. Avoid claiming “human-like AI” merely because a bot can aim and move.

---

# 8. Editor and beginner experience

The editor should first be a reliable development tool, not a polished commercial DCC application.

## 8.1 Initial editor scope

- launch/open a project;
- show a viewport;
- show scene hierarchy;
- select an entity;
- inspect/edit transforms and supported components;
- create/delete basic entities;
- show asset list and import errors;
- save/load scene;
- display logs and diagnostics;
- play/stop the current scene;
- distinguish edit mode from play mode;
- prevent accidental loss of unsaved changes.

Dear ImGui is acceptable for this phase. Visual design can evolve after the core workflows are stable.

## 8.2 Edit mode vs play mode

Play mode must run a controlled runtime world. It should not silently overwrite editor-authored state when stopped.

Initial expected behavior:
1. editor holds the editable scene;
2. pressing Play creates or loads a runtime copy;
3. gameplay changes affect the runtime copy;
4. Stop destroys the runtime copy;
5. editor state is restored;
6. saving occurs only through an explicit editor save action.

Any intentional “apply runtime changes to scene” feature is later work and must be explicit.

## 8.3 Beginner-friendly workflows

- clear names and inline descriptions;
- validated fields and safe defaults;
- useful errors with a next action;
- a sample FPS sandbox project;
- one task per guided workflow;
- “show generated code/config” where practical;
- advanced settings hidden only by presentation, never made impossible to access;
- no unexplained magic automation;
- undo/redo for editor operations once edits become non-trivial.

---

# 9. AI-native engineering system

This section specifies **M5 — AI-Native Development System** and enduring safety boundaries. It is
not the next implementation milestone: M4 first establishes the content and gameplay primitives
that the single-agent workflow will operate on.

## 9.1 AI development agent vs in-game AI

These are separate concepts.

**Development agent:** works on source code, project files, tests, assets, and editor tasks. It may call local build/test tools under defined permissions.

**Runtime AI:** features inside a running game, such as NPC dialogue or AI-assisted game creation. This is optional and must not be a dependency of core engine execution.

Do not mix their APIs, credentials, data, or failure handling.

## 9.2 Development-agent workflow

Every non-trivial task must follow this protocol:

1. **Understand:** inspect relevant source, docs, build configuration, tests, and Git status.
2. **Restate:** summarize requested behavior and explicit non-goals.
3. **Plan:** list files/modules likely to change and the tests needed.
4. **Check dependencies:** identify required libraries and interface constraints.
5. **Implement the smallest vertical slice.**
6. **Build:** compile the affected target.
7. **Test:** run relevant unit/integration tests.
8. **Inspect:** review diff for unrelated changes, unsafe assumptions, TODOs and debug leftovers.
9. **Report:** state changes, commands run, results, limitations and manual test steps.
10. **Rollback if necessary:** do not leave the repository in a knowingly broken state.

For a small obvious fix, the plan may be brief, but the build/test/review stages remain applicable.

## 9.3 Agent permissions and safety

- Agents must not delete user-authored content without explicit authorization.
- Agents must not overwrite unrelated uncommitted changes.
- Agents must inspect Git status before editing.
- Agents must not execute arbitrary downloaded binaries or scripts without review.
- Agents must not commit secrets, tokens, API keys, private certificates, or credentials.
- Network access and external services must be explicit.
- Destructive operations require confirmation.
- AI edits to protected interfaces, dependency versions, serialization formats, build infrastructure, and networking contracts require extra review.
- A failed test cannot be hidden by removing or weakening the test without a justified approved change.
- Generated assets must not silently use unlicensed or unclear-provenance material.

## 9.4 Project context files

The repository should include:
- `README.md`: what the engine is and how to build/run it;
- `docs/architecture/`: current system boundaries and data flow;
- `docs/decisions/`: short architecture decision records;
- `docs/agent/`: agent protocol, conventions, and known pitfalls;
- `CONTRIBUTING.md`: coding/testing workflow;
- a concise agent instruction file at the repository root that directs agents to this specification and current build/test commands.

Keep agent context accurate and concise. Update it when architecture changes. Do not maintain contradictory duplicate instructions.

## 9.5 AI editor features, in priority order

These are staged for M5 after M4 establishes real engine primitives; their order does not expand M4.

1. Explain selected object/system.
2. Search project assets and code.
3. Generate a plan for a requested change.
4. Propose component/configuration edits.
5. Generate a new simple gameplay component.
6. Generate tests for the component.
7. Run build/test tools and summarize output.
8. Diagnose common errors using logs.
9. Suggest fixes as reviewable diffs.
10. Create/modify scenes from natural language.
11. Assist with asset import and validation.
12. Coordinate multiple agents only after single-agent changes are reliable.

The agent must not make unreviewed architectural changes just because the user requested a high-level feature. It should ask for clarification only when an unresolved choice materially affects behavior, safety, architecture, cost, or compatibility. Otherwise, follow the documented defaults.

## 9.6 Agent acceptance criteria

A request such as “add a configurable rifle” should produce:
- a short plan;
- a clear list of changed files;
- validated weapon data;
- implementation using existing interfaces;
- tests for firing/reload/ammo behavior;
- a successful build;
- an in-editor or in-game demonstration path;
- a concise report of what is and is not implemented.

If the request cannot be completed, the agent must report the precise blocker rather than creating a fake stub that appears complete.

---

# 10. Testing and quality contract

## 10.1 Test layers

**Unit tests:** isolated math, configuration parsing, state transitions, weapon cadence, ammo, health, IDs and serialization helpers.

**Integration tests:** engine startup/shutdown, scene load/save, asset import, physics interaction, renderer initialization where CI hardware permits, and gameplay loops.

**End-to-end tests:** launch sandbox, move, fire, hit a target, observe damage, restart, and exit.

**Performance tests:** frame time, simulation time, memory, asset load time, entity counts, draw calls and later network latency/packet rates.

**Manual visual tests:** image quality, animation feel, visual artifacts, controller comfort, and subjective responsiveness.

Do not claim a visual feature is verified only because a unit test passes. Do not claim networking is production-ready from a localhost-only demonstration.

## 10.2 Minimum CI gates

A change should not be marked complete until applicable checks pass:
- configure/build succeeds;
- compiler warnings are reviewed and new warnings are not ignored casually;
- unit tests pass;
- relevant integration tests pass;
- formatting/lint checks pass;
- no accidental generated files or secrets are included;
- a diff review finds no unrelated changes;
- docs/config are updated where behavior changed.

If a GPU-specific test cannot run in CI, clearly mark it as requiring manual validation and provide exact steps. Do not silently treat it as passed.

## 10.3 Definition of Done

A feature is done only when:
1. it meets written acceptance criteria;
2. code is integrated into the actual runtime/editor path;
3. error cases are handled;
4. relevant tests exist and pass;
5. build and startup remain functional;
6. performance impact is understood at the feature's current scale;
7. logs/debugging are sufficient to diagnose common failures;
8. documentation is updated;
9. there are no placeholder implementations presented as finished;
10. the agent reports tested facts separately from assumptions.

---

# 11. Milestone roadmap

Milestones are dependency ordered. Dates are intentionally omitted because duration depends on the
developer's available time, hardware, and debugging complexity. **Current roadmap status (6 October
2026): M0–M3, M4.1–M4.3 and M4-VS1 Starter FPS Vertical Slice are complete, including the professional
M3 editor UI pass and M4.3 Blueprint authoring/instance vertical slice. M4.4 Animation Foundation is
complete; M4.5 Audio Foundation is accepted, including the reported physical-device listening check;
M4.6 Navigation Foundation is complete (6 October 2026). M4.7/M4.8 and M5 remain in specification
order. M5 is intentionally deferred until M4 establishes the engine concepts and runtime consumers it
will use.**

## M0 — Repository and build foundation — COMPLETE

Deliver:
- repository skeleton;
- CMake presets;
- dependency policy;
- formatter and warning configuration;
- CI build and test job;
- app executable that starts, logs, and exits cleanly;
- concise architecture decision records.

Exit criteria:
- clean clone can configure and build using documented steps;
- CI reproduces the build;
- invalid setup produces a useful error;
- no empty fake subsystems are counted as delivered features.

## M1 — Renderer / 3D — COMPLETE

Deliver:
- SDL3 window/input;
- Vulkan initialization;
- camera;
- mesh and depth rendering;
- simple material/texture;
- resize handling;
- logs and frame-time counter;
- test scene.

Exit criteria:
- launch into a visible scene;
- render multiple objects correctly;
- resize/minimize/restore without crashing;
- renderer errors are visible;
- clean shutdown.

## M2 — Playable FPS — COMPLETE

Deliver:
- physics integration;
- first-person movement and camera;
- gravity, jumping, collision;
- test arena;
- hitscan rifle;
- ammo/reload;
- target health and damage;
- crosshair and debug overlay.

Exit criteria:
- player can move, aim, fire, hit, damage, reload and restart;
- gameplay timing does not depend on render FPS;
- core state transitions have automated tests.

**This remains the first major product proof.** Its completion is a prerequisite for the subsequent
editor and content/gameplay tooling, not permission to skip their separate acceptance criteria.

## M3 — Editor + professional UI — COMPLETE

Deliver:
- editor application;
- hierarchy and synchronized selection;
- transform editing;
- entity creation/deletion;
- scene/project save/load and unsaved-change protection;
- asset browser/import diagnostics;
- play/pause/stop separation;
- professional, responsive editor workspace and documented visual system.

Exit criteria:
- user can create and save a simple arena without editing scene data by hand;
- stopping play does not corrupt the authored scene;
- malformed scenes fail gracefully;
- Debug and Release builds, CTest, native GUI workflows, formatting and diff checks pass.

The final visual pass evidence is recorded in `docs/agent/validation-editor-ui-visual.md`. M4 must
preserve the editor workflows and visual system; editor redesign is not part of M4.

## M4 — Content & Gameplay Foundation — ACTIVE

**Purpose:** build the minimum coherent content/gameplay primitives that make AI-driven game
creation practical. M4 is bounded by the vertical slices below; it is not a general “build everything
needed for an FPS” milestone. Prefer the current engine and M3 asset/project systems. Keep new types
narrow, engine-owned and backed by actual consumers. Do not introduce a generic configuration or
plugin framework without a concrete use case.

### M4.1 — Resource / Content Foundation — COMPLETE

Deliver:
- stable engine-owned resource IDs and project-relative source/imported references;
- explicit resource states: Missing, Loading, Ready, Failed;
- source-to-imported dependency tracking and versioned import metadata;
- cache invalidation and reload semantics that avoid dangling references;
- root-confined paths, actionable importer diagnostics, and clear asset dependencies;
- synchronous loading/reload where sufficient; no large asynchronous streaming system.

Verification and intentional limits are recorded in `docs/agent/validation-resource-foundation.md`
and ADR 0012.

Acceptance:
- repeated references resolve to one stable resource identity rather than uncontrolled copies;
- changing a source invalidates/reimports dependents predictably;
- consumers receive a valid resource after reload or an explicit invalid state;
- missing, corrupt, unsupported, and out-of-root assets are distinguishable and actionable;
- focused resource lifecycle, dependency, invalidation, and path tests pass.

### M4.2 — Data-Driven Gameplay

Deliver:
- a validated, versioned engine-owned `GameObjectBlueprint` resource with stable ResourceManager
  identity, typed component schemas, serialization, lifecycle and dependency tracking;
- scene-owned `GameObjectInstance` references and sparse typed overrides where needed, with Transform
  retained as instance state and runtime resolution into existing entity consumers;
- a `WeaponComponent` composed by a game-object Blueprint and consumed by the working weapon runtime;
- a `PlayerDefinition` only if it gives player composition a real consumer beyond current tuning;
- damage, game-mode or bot components only alongside their real M4 consumers;
- runtime gameplay consumes definitions through existing interfaces, not editor widgets.

The Blueprint/component model is a small typed composition system, not visual scripting, a generic
property bag or a full ECS conversion. Weapon firing/damage behavior remains in gameplay systems.
Blueprint creation/editing UI and broad instance-authoring workflows are M4.3 scope. Design and
verification are recorded in `docs/architecture/game-object-composition.md`, ADR 0013, and
`docs/agent/status.md`.

Acceptance:
- create and run a second weapon or gameplay variation by changing validated data, without
  recompiling gameplay code;
- malformed/unknown versions and invalid ranges fail with useful diagnostics;
- tests cover loading, validation, and runtime behavior for the changed definition;
- no monolithic generic config framework or duplicate unused schema exists.

### M4.3 — Prefabs / Reusable Game Objects

Deliver:
- versioned reusable groups of entities and supported components with resource references;
- create, save, instantiate, edit, and apply explicit instance overrides in the existing editor;
- validation and graceful handling of missing or incompatible references.

Acceptance:
- author a reusable gameplay object once, instantiate it at least twice, and preserve per-instance
  overrides through save/load;
- prefab edits have defined propagation behavior and do not silently overwrite overrides;
- invalid versions, components, or asset references fail safely with actionable diagnostics;
- serialization and editor workflows have automated/native coverage.

### M4-VS1 — Starter FPS Vertical Slice

**Purpose:** establish a small, coherent, project-backed FPS reference game using the M0–M4.3
systems already in the repository. This integration milestone precedes M4.4 without changing the
scope or acceptance criteria of the later M4 subsystems.

Deliver:
- a project-backed editable starter scene containing a readable, collidable graybox arena;
- the existing FPS player, hitscan Combat, targets, and HUD operating on that authored scene;
- at least two ResourceManager-backed weapon GameObjectBlueprint assets whose data changes runtime
  behavior through the same Combat implementation;
- the minimum player-health/damage/death/reset path needed for this vertical slice, without a general
  attribute or respawn framework;
- a simple starter-game start/pause/restart/return flow that remains distinct from editor Play/Stop;
- editor open/edit/save/play/stop and project/scene save/reload compatibility for the starter content.

Acceptance:
- launching the sandbox clearly identifies the starter FPS and enters its playable project scene;
- the scene and Game Object resources load, save, and reload through existing project/resource APIs;
- movement, look, shooting, reload, damage, target defeat/reset, and both Blueprint weapon variants
  are exercised by focused automated integration tests;
- basic HUD state follows runtime health, ammo, weapon, and hit state without owning gameplay data;
- editor Play/Stop leaves authored scene state unchanged, and starter content remains editable;
- applicable Debug/Release, integration, formatting, and renderer/editor visual checks pass;
- no M4.4+ or M5 subsystem is implemented as part of this vertical slice.

Intentional limits: no bots, navigation, animation, audio, packaging, multiplayer, generic UI framework,
advanced player attributes, or high-detail art. The executable remains the development sandbox; M4.8
owns reproducible packaged distribution.

### M4.4 — Animation Foundation — COMPLETE (6 October 2026)

Deliver:
- skeletal mesh import with validated skeleton and skinning data;
- versioned/imported animation clips and playback on a scene entity;
- a real, visible sandbox/runtime consumer;
- a basic blend or state transition only when required to demonstrate the working path.

Acceptance:
- import and render a licensed/original skeletal test asset with a playing clip;
- validate skeleton, indices/weights, clip data, and unsupported features;
- Debug/Release tests cover import failures and deterministic playback state;
- no empty animation API or full authoring graph is claimed complete.

### M4.5 — Audio Foundation — COMPLETE (6 October 2026)

Deliver:
- a maintained audio dependency selected and reviewed under §3.1;
- engine-owned sound resource, source, and listener interfaces;
- play/stop, spatial position, and basic distance attenuation through the M4.1 resource path;
- one sandbox consumer, such as firing or impact feedback.

Acceptance:
- a real sound asset loads and plays in the sandbox, can be stopped, and changes level with
  listener/source distance;
- missing device/resource and invalid asset errors are actionable;
- unit/integration tests cover state and resource errors without requiring audible assertions;
- existing no-audio/headless behavior remains safe; no full mixer is required.

Manual physical-device acceptance reported PASS on 6 October 2026: firing `rifle-shot.wav` was audible;
`signal-loop.wav` was audible and changed perceived level with distance; pause/resume behaved correctly;
returning with Q stopped the loop. Automated coverage and build results are recorded in
`docs/agent/status.md` and ADR 0015.

### M4.6 — Navigation Foundation — COMPLETE (6 October 2026)

Deliver:
- select and pin a maintained navigation solution if it materially fits the sandbox;
- generate or load a navigation representation from the test arena;
- path query and path-following interfaces with validated failure states;
- editor/runtime debug visualization for the navigation result.

Acceptance:
- a test query finds a valid route around blocking geometry, rejects unreachable destinations,
  and path following reaches its destination within a defined tolerance;
- generated/loaded data is versioned and reports stale or invalid inputs;
- tests cover route correctness and failure cases; visualization is manually inspected.

Verification and implementation limits are recorded in `docs/architecture/navigation.md`, ADR 0016,
and `docs/agent/status.md`. The native editor/runtime navigation visualization was manually inspected;
the supported bake input is static collision-enabled box colliders in a single tile.

### M4.7 — Basic Bot Foundation

Deliver:
- one FPS bot using M4.2 definitions and M4.6 navigation;
- movement, line-of-sight perception, target selection, reaction time, and configurable aim error;
- existing weapon, health, damage, and scene systems;
- small explicit decision/state logic (for example idle, navigate, engage, defeated).

Acceptance:
- in a repeatable sandbox test, the bot navigates around an obstacle, does not perceive through
  blocking geometry, and can engage a valid target after its configured reaction delay;
- aim error and reaction time affect behavior through data;
- tests exercise movement/perception/engagement and invalid configuration;
- the bot receives no privileged target state unless an explicit mode/config grants it;
- make no “human-like AI” or advanced behavior-tree claim.

### M4.8 — Packaged Sandbox

Deliver:
- a reproducible package command for the current Windows sandbox project;
- project/scene, required runtime assets, shaders, and required runtime binaries in the package;
- startup outside the editor with useful missing-file/dependency diagnostics.

Acceptance:
- package from a clean build output and launch it outside the editor;
- open the packaged project/scene and exercise the playable FPS loop;
- validate on a clean supported Windows environment or a documented clean-machine image;
- verify the package does not rely on editor-only libraries, source-tree paths, developer preferences,
  or credentials.

### M4 exit criteria

M4 is complete only when all of the following pass:
1. Resources have stable IDs and validated lifecycle/state.
2. Gameplay configuration is sufficiently data-driven for a real gameplay variation.
3. Reusable prefabs can be authored and instantiated with validated overrides.
4. A real skeletal animation proof of concept works through the resource/editor/runtime path.
5. A real minimal audio path works.
6. Navigation works in the sandbox.
7. A basic bot can navigate, perceive, and engage targets.
8. The sandbox can be packaged and run outside the editor.
9. Existing M0–M3 functionality remains intact.
10. Debug and Release builds pass with project warnings treated as errors.
11. Relevant unit and integration tests pass.
12. GUI/editor tests pass; required visual checks are manually inspected.
13. Formatting and diff checks pass.
14. Documentation and applicable ADRs are updated.
15. No placeholder subsystem is counted as complete.
16. Performance/resource implications are recorded at the implemented scale.

Do not start M5 AI-system implementation until M4 exit criteria are satisfied. M4 is not a reason to
add multiplayer, matchmaking, advanced networking, AAA rendering, advanced AI orchestration,
procedural worlds, full visual scripting, or massive open worlds.

## M5 — AI-Native Development System

M5 is the next major capability after M4. The agent operates on the M4 engine vocabulary and real
resource, gameplay, prefab, animation, audio, navigation, bot, and packaging workflows. The product
goal is reliable AI-assisted game creation, not merely a chat panel inside the editor.

Deliver:
- repository/project and engine-aware context with bounded, inspectable access;
- natural-language task understanding and clarification when architectural choices materially matter;
- plans that name scope, files, dependencies, tests, acceptance criteria, and risks;
- reviewable source/config/scene/prefab changes;
- supported commands for project/asset search, gameplay definition/config generation, scene/prefab
  changes, build/test, diagnostics, error analysis, preview, acceptance, and rollback;
- explicit permissions, visible tool actions/results, auditable task history, and safe revert;
- one reliable agent and controlled tool interface first; no autonomous multi-agent system initially.

Exit criteria:
- one agent can create a small data-driven gameplay variation using M4 primitives, include tests,
  build/package/preview it, and present the exact changes for review;
- architecture-sensitive actions require explicit review/permission;
- failed or rejected work can be rolled back without losing unrelated user changes;
- all tools and results are visible and auditable;
- the engine and editor continue to work without provider credentials or network access;
- provider integration, if added, stays development-only and replaceable; it is not a runtime dependency.

## M6 — Multiplayer Vertical Slice

Deliver:
- dedicated server process;
- authoritative player/game state;
- network transport abstraction and selected implementation;
- connection/session lifecycle;
- replication of player transforms and basic state;
- server-validated firing and damage;
- client interpolation;
- prediction/reconciliation for responsive movement;
- latency/loss simulation tests;
- reconnect/disconnect handling.

Exit criteria:
- multiple clients join a controlled server;
- server owns authoritative outcomes;
- clients see coherent movement and combat;
- tests cover latency, packet loss, malformed messages and disconnects;
- security assumptions and known limitations are documented.

Do not add ranked matchmaking, global server fleets, voice chat, or complex anti-cheat until this
slice is reliable.

## M7 — Production Rendering & Content

Deliver incrementally:
- physically based material refinement and import coverage;
- shadow quality improvements;
- post-processing;
- temporal anti-aliasing or suitable upscaling integration;
- animation blending/authoring improvements beyond the M4 proof of concept;
- particles and audio polish beyond the M4 minimal audio path;
- world/asset streaming;
- level design workflows;
- profiling and quality scalability.

Exit criteria:
- defined visual scenes meet declared quality and performance targets on reference hardware;
- performance regressions are measurable;
- quality settings have predictable resource costs.

## M8 — Production / Competitive Readiness

Deliver incrementally:
- robust network simulation;
- server deployment/monitoring;
- matchmaking integration;
- replay/diagnostic support if required;
- anti-cheat integration and threat modeling;
- patching and version compatibility;
- crash reports and opt-in telemetry;
- production packaging and update workflow;
- accessibility and control settings;
- load/stress tests;
- documented supported platforms/hardware.

Exit criteria:
- release criteria are defined and met through reproducible tests, not marketing claims;
- operational failure modes are understood;
- game-specific content, art, sound, design, QA, and live operations have been separately planned.

---

# 12. First sprint: exact implementation sequence

This records the original foundation sprint sequence. Its acceptance is historical; current work
must follow §11 and the live state in `docs/agent/status.md`. Do not replay completed tasks. Do not
parallelize dependent work until its interfaces exist.

## Task 1 — Verify development environment

- Document Windows version, compiler version, CMake and Ninja versions.
- Choose a reproducible dependency method.
- Add build instructions to README.
- Verify a clean configure/build.
- Do not begin engine code before the build can be reproduced.

**Acceptance:** another developer can follow the README on a clean checkout and build the starter executable.

## Task 2 — Application shell

- Create an application entry point.
- Initialize logging.
- Parse a minimal set of command-line options.
- Initialize SDL3 and create a window.
- Process quit and resize events.
- Exit cleanly.

**Acceptance:** app opens a window, logs startup/shutdown, and exits without hanging.

## Task 3 — Timing and input

- Add a monotonic timer.
- Track frame delta and rolling frame-time statistics.
- Add keyboard/mouse state.
- Handle focus loss and mouse capture.
- Avoid gameplay-specific logic in the platform module.

**Acceptance:** input state is correct after focus changes and frame-time data is visible.

## Task 4 — Renderer bootstrap

- Create Vulkan instance/device/swapchain with validation where supported.
- Handle swapchain recreation on resize.
- Add a minimal render pass/pipeline and clear the screen.
- Log device/API errors clearly.
- Shut down in correct resource order.

**Acceptance:** stable clear-color frame, resize support, no validation errors from normal operation.

## Task 5 — Mesh and camera

- Define engine math conventions.
- Create camera/view/projection handling.
- Upload a simple mesh.
- Render depth-tested geometry.
- Add basic transform handling.

**Acceptance:** render a floor and multiple objects with correct depth and camera movement.

## Task 6 — Physics and player

- Integrate Jolt.
- Create static test arena collision.
- Add player capsule/character control.
- Add gravity and jumping.
- Separate simulation tick from rendering.

**Acceptance:** player walks on the floor, collides with walls, and cannot jump indefinitely.

## Task 7 — Hitscan combat

- Implement raycast-based firing.
- Create target objects with health.
- Add fire cadence, ammo, reload and crosshair.
- Add visible hit feedback and useful logs.

**Acceptance:** shots hit only valid targets, damage is applied once per valid hit, ammo and reload are correct.

## Task 8 — Automated test and demo path

- Add unit tests for weapon and health state.
- Add a repeatable integration/demo scenario.
- Document controls.
- Add a one-command run path where practical.
- Record known limitations.

**Acceptance:** the demo is reproducible and all applicable tests pass.

Historical gate: M3 editor work was to start only after Tasks 1–8 were stable. M0–M3 are now
complete; M4 is the next milestone under §11.

---

# 13. Performance, scale and reference hardware

“AAA-capable” must be translated into measured targets. Initial targets are provisional until reference hardware is selected.

Track:
- CPU frame time and GPU frame time separately;
- average, p95 and p99 frame time;
- simulation tick duration;
- memory and VRAM usage;
- startup and level load time;
- asset import duration;
- entity counts and draw calls;
- network RTT, packet loss, bandwidth and correction frequency in later phases;
- build time and incremental build time.

Do not optimize based on average FPS alone. Frame pacing matters. Every benchmark must record scene, resolution, quality settings, hardware, build type, and test duration.

The engine should have quality tiers and graceful fallback paths over time. A high-end rendering feature must not make the editor unusable on development hardware.

---

# 14. Multiplayer requirements and constraints

Multiplayer is a major subsystem, not a checkbox.

## 14.1 Authority model

For competitive play, the dedicated server owns authoritative gameplay outcomes, including damage, health, ammunition validity, match state and relevant movement validation. Clients send inputs/commands and render predicted/presented state.

## 14.2 Required concepts before implementation

- server/client roles;
- connection/session lifecycle;
- entity identity across network boundaries;
- replicated fields and update policy;
- reliable vs unreliable message policy;
- snapshot sequencing and timestamps;
- interpolation buffers;
- prediction and reconciliation;
- lag compensation and its fairness limits;
- packet validation and size limits;
- timeouts, reconnects and version compatibility;
- latency, jitter and packet-loss simulation;
- anti-cheat threat model.

## 14.3 Security constraints

- Never trust a client-provided hit or damage result.
- Validate message lengths, ranges, IDs and state transitions.
- Rate-limit abusive inputs where appropriate.
- Avoid sending secrets to clients.
- Do not claim perfect cheat prevention.
- Keep authoritative server logic testable without graphics.
- Document what the server can and cannot validate.

---

# 15. Project and asset format policy

The engine must distinguish:
- **project files:** settings, asset references, scene lists and project metadata;
- **source assets:** user-provided or authored source files;
- **imported assets:** normalized runtime-ready representations;
- **runtime state:** transient state while the game is running;
- **build output:** packaged, versioned release artifacts.

All serialized formats need a version number and migration policy. Unknown future versions should fail safely rather than be silently overwritten. Save operations should be atomic where practical: write a temporary file, validate, then replace the target.

Asset paths must remain inside the project root unless an explicit external asset policy allows otherwise. Handle case sensitivity and path separators deliberately. Do not store absolute developer-specific paths as the only reference to an asset.

---

# 16. Documentation and decision records

For each significant architecture choice, create a short decision record with:
- title and status;
- context/problem;
- chosen option;
- alternatives considered;
- consequences/trade-offs;
- date and owner/approver.

Required initial decisions:
1. C++ and compiler baseline;
2. CMake/dependency strategy;
3. SDL3 platform boundary;
4. Vulkan renderer boundary;
5. Jolt physics integration;
6. ECS choice;
7. scene/project serialization;
8. coordinate and unit conventions;
9. simulation timing model;
10. AI agent permission model;
11. networking authority model before M6;
12. asset format/import pipeline.

Keep this specification as the product-level source of truth. More detailed subsystem documents may refine it, but contradictions must be resolved explicitly.

---

# 17. Risks and mitigation

| Risk | Why it matters | Mitigation |
|---|---|---|
| Scope explosion | A complete engine is a multi-year effort | Deliver milestones in order; reject unrelated features until the current exit criteria pass. |
| AI-generated inconsistent architecture | Agents can invent incompatible abstractions | Read this spec, inspect code, use narrow interfaces, require tests and review diffs. |
| Graphics complexity | Vulkan has a steep learning curve | Build one visible rendering capability at a time; use validation layers and reference scenes. |
| Dependency churn | Build failures and licensing uncertainty | Pin versions, document licenses, and upgrade deliberately. |
| Networking retrofit | FPS feel and authority are tightly coupled | Keep timing, commands and state ownership explicit from the start. |
| Performance assumptions | Feature presence does not imply acceptable performance | Benchmark on defined hardware and use frame-time budgets. |
| Asset pipeline bottleneck | Good gameplay needs good content | Use standard formats, clear import errors and reusable example assets. |
| Overengineering | Too many abstractions slow the first result | Add abstractions only for clear boundaries or real requirements. |
| AI runtime coupling | API outages could break the engine/editor | Keep model calls optional and isolated from runtime fundamentals. |
| Unrealistic AAA expectations | AAA quality requires content, QA and operations in addition to code | Define measurable capability targets and plan game production separately. |

---

# 18. Open questions and default resolutions

To prevent agents from blocking on routine choices, use these defaults unless the project owner explicitly changes them:

- **First OS:** Windows x64.
- **First game mode:** local single-player sandbox.
- **First weapon:** hitscan rifle.
- **First level:** small graybox arena made of primitive geometry.
- **First rendering goal:** stable, correct 3D rendering, not photorealism.
- **First physics goal:** reliable player collision and raycasts.
- **First editor goal:** functional developer UI, not commercial-grade visual polish.
- **First AI goal:** code changes with tests and reviewable diffs, not autonomous multi-agent orchestration.
- **First multiplayer goal:** not in M1/M2; architecture-aware now, actual dedicated server in M6.
- **First content policy:** use original primitives and assets with known licenses.
- **First performance goal:** stable behavior and measurements on one declared reference machine.
- **First distribution goal:** local development build, then packaged Windows sandbox.

If an actual blocking ambiguity remains, ask one focused question and explain why the answer changes implementation. Do not ask the owner to re-decide choices already settled here.

---

# 19. Instructions to every AI implementation agent

Before doing any work, follow this checklist:

1. Read this document and relevant architecture decision records.
2. Inspect repository status and current branch.
3. Read the relevant code before proposing a rewrite.
4. Identify the milestone and acceptance criteria the task belongs to.
5. State assumptions and non-goals.
6. Make the smallest complete change that advances the milestone.
7. Avoid implementing future-phase systems prematurely.
8. Add or update tests.
9. Run the documented build and relevant tests.
10. Review the diff and preserve unrelated user changes.
11. Update documentation if interfaces or behavior changed.
12. Report exactly what was implemented, tested, not tested, and deferred.

**Forbidden shortcuts:**
- claiming an interface is implemented when it is only a stub;
- using fake data to disguise missing functionality;
- silently replacing the selected stack;
- disabling failing tests to obtain a green build;
- creating broad abstractions with no current use;
- introducing external services as hidden requirements;
- making “AAA-ready” claims without evidence;
- rewriting working modules without a task-specific reason;
- implementing a feature without defining how to verify it.

## Required completion report format

At the end of each task, provide:

- **Implemented:** concrete behavior added.
- **Files changed:** list and purpose.
- **Build:** exact command and result.
- **Tests:** exact commands and results.
- **Manual verification:** steps and observed outcome, or clearly state not performed.
- **Known limitations:** concrete remaining gaps.
- **Architecture impact:** any interface/dependency/format changes.
- **Next task:** the smallest logical next step.

---

# 20. Final acceptance definition

The first meaningful release is not a screenshot, a code skeleton, or a rendered triangle alone. It is a reproducible Windows desktop build in which a user can:

1. launch the engine;
2. enter a simple 3D test arena;
3. move and look around in first person;
4. jump and collide correctly with the environment;
5. aim and fire a rifle;
6. hit a target and observe damage;
7. reload and continue playing;
8. inspect useful debug information;
9. exit and relaunch without state corruption;
10. run the relevant automated tests successfully.

M0–M3 establish the playable sandbox and professional scene-authoring editor. The next release
establishes the M4 content/gameplay foundations; the following major capability is the M5
AI-native development system that uses those proven engine primitives. Multiplayer and production
rendering/content follow only after the preceding foundations are stable.

The long-term ambition is a serious, extensible FPS engine with a high technical ceiling. The way to reach it is disciplined sequencing, explicit interfaces, measurable acceptance criteria, and AI agents constrained by a coherent engineering contract.

**Final instruction:** identify the next unfinished milestone from §11 and `docs/agent/status.md`,
then implement only its next smallest verifiable task. Do not attempt to build the entire roadmap in
one generation or one pull request.
