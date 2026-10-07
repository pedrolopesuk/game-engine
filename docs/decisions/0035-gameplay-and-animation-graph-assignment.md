# ADR 0035: Assignable gameplay and animation graphs

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: R3 issue #18 and R5 issue #32, graph runtime integration

## Context

The `.fpsgraph` interpreter and `.fpanim` pose graph runtime exist, but graph state is not attached
to GameObject composition and only the sandbox has an application-level script consumer. Editor Play
and the sandbox currently construct animation playback independently. The integration must retain
version-1 `.fpsobj` compatibility, preserve clip-only animation, and make authored graph selection
observable and validated without introducing graph editors.

## Decision

- Add `ScriptComponent { graphResource }` to the closed GameObject component variant. Add an optional
  trailing `graphResource` string to `AnimationComponent`; a non-empty graph path selects graph
  playback instead of the clip fields. Empty paths preserve the existing clip behavior. These fields
  are project-relative `.fpsgraph`/`.fpanim` source paths, validated under the project asset root.
- Extend version-1 `.fpsobj` component records by appending the new component record/field. Legacy
  documents that omit them retain the no-script and clip-only defaults; no existing asset is rewritten.
  Reflection descriptors remain the canonical typed property metadata.
- ResourceManager owns bounded graph source snapshots and stable identity for the two graph kinds. Loading and
  validation are synchronous at Play/startup; a missing, out-of-root, malformed, or non-compiling
  graph produces a resource diagnostic and does not silently create an instance. Active instances
  retain compiled/parsed snapshots for the duration of the runtime world; edits are observed on the
  next Play rather than mutating live instances.
- Add one engine-owned `GameplayGraphRuntime` used by both editor Play and the sandbox. It resolves
  ScriptComponents from the same resolved GameObject instances, creates one bounded VM instance per
  scene entity, emits `OnBegin` once at start, `OnTick(delta)` once per fixed gameplay step, and
  `OnHit(damage)` for Combat damage on that entity. Existing native bindings and per-event VM budgets
  remain authoritative; runtime diagnostics are routed to the existing log/status surfaces.
- Extend the engine-owned AnimationSystem to own either clip playback or a GraphPlayer for each
  entity. The graph asset is validated against the same skeletal Mesh snapshot; declared parameter
  defaults are used unless set through the runtime API. Graph pose output feeds the existing CPU
  deformation/render-buffer path in both runtime consumers. A graph assignment supersedes the clip
  fields, while no graph leaves them unchanged.
- Blueprint Inspector adds/removes ScriptComponent and provides extension-filtered validated graph
  pickers. Animation exposes a `.fpanim` picker and validation. Inherited component views stay
  read-only. Content Drawer recognizes both graph extensions and provides validation/open-in-explorer
  actions; no node editing, debugger, hot reload, montages, or graph authoring is included.

## Alternatives considered

- A separate `AnimationGraphComponent`: rejected for now because AnimationComponent already denotes
  the one animation behavior and an optional source is the smallest compatible extension.
- Duplicate script orchestration in editor and sandbox: rejected because event order, failure behavior,
  and budgets would drift. The shared runtime object owns graph instances and lifecycle dispatch.
- Serialize graph contents into `.fpsobj`: rejected because both graph formats are independently
  versioned resources with runtime-specific validation and diagnostics.
- Change `.fpsobj` version: rejected because the format already supports omitted optional component
  records/fields, so additive defaults preserve existing v1 assets without migration.

## Consequences and remaining work

Both graph runtimes become usable by authored GameObjects in Editor Play and sandbox. Script state is
runtime-only; `OnHit` currently carries damage as a single numeric argument, while broader hit context,
entity/component function data flow, lifecycle hot reload, and script graph authoring/debugging remain
future work. Animation graph parameters begin at declared defaults; an editor parameter panel and
runtime gameplay-to-animation parameter binding are not part of this integration. Graph assets load
synchronously and active snapshots are replaced only by starting a new Play session.

This slice does not implement the full issue #18 vocabulary (macros, interfaces, inheritance, native
code generation) or the full issue #32 roadmap (montages, curves, sync groups, Anim LOD, animation
editors, IK or motion matching). Existing `.fps`, `.fpsobj`, `.fpsmesh`, and `.fpsproj` assets must
continue loading unchanged.

## Verification plan

Focused tests cover old/new `.fpsobj` round-trip, graph resource path/compile/missing failures, shared
runtime lifecycle and OnHit delivery, graph-driven state changes through a parameter, clip-only
compatibility, starter-project target behavior, and editor graph asset discovery/validation. Debug and
Release CTest, clang-format, format check, and diff check are required. Native editor/sandbox behavior
and rendered graph animation require human verification.

Human review is requested for component shape, `.fpsobj` append-only compatibility, snapshot ownership,
fixed-step lifecycle/event semantics and limits on graph tooling/parameters.
