# ADR 0030: Visual scripting runtime first slice

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: R3 issue #18, Visual scripting runtime

## Context

Issue #18 asks for graph-authored runtime behavior, a bounded execution model, typed variables,
events/functions, compile diagnostics and a real game consumer. The existing `.fpsobj` format is a
typed composition document, not an execution graph. Graph-editor and debugger work is tracked
separately; no serialized existing `.fps`, `.fpsobj`, `.fpsmesh` or `.fpsproj` content may regress.

## Decision

- Use a deterministic interpreted instruction VM for the initial runtime. Compilation validates and
  lowers source graph records to a compact instruction list; it does not emit native code. Every event
  dispatch has a finite instruction budget and call-depth bound. Latent delay explicitly suspends and
  resumes through caller-provided time advancement.
- Store graphs as version-1 `.fpsgraph` text documents using the shared
  `scene::migrateVersionedDocument` header/version negotiation. Graph assets are standalone; graph
  execution state is per instance and is never serialized into `.fps`/`.fpsobj`. The first sandbox
  consumer opts into one asset by project-relative path. A typed GameObject behavior component is a
  follow-on integration step, not part of this runtime foundation slice.
- Keep the module engine-owned and isolated from editor/renderer dependencies. Native functions and
  event entry points are supplied through explicit binding tables; script values are closed to bool,
  int, float, vec3, string and entity id. No runtime provider/network dependency is introduced.
- The first consumer is a small opt-in starter-arena hit-event graph. If the optional graph asset is
  absent, existing hit handling remains unchanged.
- This slice does not deliver graph editing UI, debugging, macros, interface dispatch, or Blueprint
  inheritance. Native C++ code generation remains a later option only if VM profiling and concrete
  requirements justify revisiting the safety, portability and build-time tradeoffs.

## Alternatives considered

- C++ code generation: deferred. It can optimize hot graphs, but introduces generated-source/build
  lifecycle, toolchain-specific failure paths, and a larger trust boundary before the graph language
  and hot-reload contract have stabilized. It is not needed for the bounded first consumer.
- Reuse `GameObjectBlueprint` as graph storage: rejected because its composition schema must remain
  stable and it has no execution/lifecycle model. The graph is a separate versioned asset.
- Unbounded general-purpose scripting or external VM dependency: rejected for this slice. A closed
  engine-owned value set and explicit budgets minimize dependencies and make execution reproducible.

## Consequences and remaining work

The first runtime supports a compact typed graph language and caller-owned native bindings. It does not
yet provide typed graph data-flow for function arguments/results, a GameObject behavior component,
editor Play integration, graph editor UX, debugger/watch/breakpoint support, hot reload of active
instances, macros/interfaces, Blueprint inheritance, or optimized native code generation. The starter
consumer demonstrates a hand-authored hit-event graph in the sandbox runtime. Absent optional behavior
preserves legacy runtime behavior.

## Verification plan

Focused tests cover graph serialization, validation diagnostics (including node ids), execution order,
branching, variables, function/event bindings, latent timing, instruction/call limits, deterministic
repeat runs, malformed documents, and the starter consumer. Debug/Release CTest, formatting and diff
checks are required. Native GUI/visual checks are listed separately and are not inferred from tests.

Human review is requested for the interpreted-VM choice and limits, versioned graph asset/component
boundary, event/timer semantics, and deferral of code generation, macros/interfaces/inheritance, editor
and debugger tooling.
