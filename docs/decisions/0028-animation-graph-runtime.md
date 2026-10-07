# ADR 0028: Animation graph runtime first slice

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: R5 issue #32, Animation graph runtime

## Context

M4.4 provides deterministic single-clip playback and CPU skinning. Issue #32 names a larger
production animation system, while the requested first slice needs blend evaluation, transitions,
events, root motion, and validated versioned graph data without changing existing starter content or
introducing editor graph tooling.

## Decision

- Represent sampled animation as engine-owned local joint poses containing translation, quaternion
  rotation, and scale. Continue using the existing hierarchy, inverse binds, and CPU deformation path.
- Store authored graph definitions in standalone text `.fpanim` assets. The format uses the shared
  `fps::scene::migrateVersionedDocument` version negotiation and is version 1; no existing
  `.fpsobj`, `.fps`, `.fpsmesh`, or `.fpsproj` bytes change. Graph definitions reference clip names
  from the associated skeletal Mesh and remain separate from transient per-entity runtime state.
- Keep the first graph vocabulary bounded: clip nodes, 1D blend nodes, optional joint-mask layered
  blending, named bool/float parameters, and a state machine with clip/blend node states and
  condition-driven crossfades. Reject invalid references, cycles, duplicate names, malformed ranges,
  and unsupported graph forms with diagnostics before evaluation.
- Keep graph playback opt-in; entities using the existing `AnimationComponent` clip fields continue
  unchanged. Graph evaluation returns CPU pose/deformation inputs and deterministic per-advance
  notifies/root-motion deltas; no renderer types cross the animation boundary.
- Preserve single-threaded deterministic evaluation for this first slice. Graph editor, inspector
  integration, ResourceManager registration, montages, curves, sync groups, IK, motion matching,
  compression, Anim LOD, and GPU skinning remain deferred.

## Alternatives considered

- Embed graph nodes in `.fpsobj` `AnimationComponent`: rejected for this slice because it would
  enlarge the component serializer and reflection/Inspector surface without an authoring workflow;
  standalone assets give the graph its own bounded schema and version negotiation.
- Reuse a generic graph/Blueprint VM: rejected because there is no shared graph runtime yet and the
  animation requirements need typed pose operations, not arbitrary gameplay execution.
- Replace CPU skinning or add renderer integration: rejected because the current CPU path is the
  working consumer and renderer ownership is changing independently.

## Consequences and remaining work

`.fpanim` is versioned and parsed independently but references clips by stable mesh-local name, so
the caller must supply the matching skeletal Mesh when loading/evaluating. This first slice does not
add ResourceManager identity/reload, Blueprint selection, editor authoring, or a shipped locomotion
graph asset. Existing clip-only components and the waving banner remain the compatibility baseline.
Pose blending is local-TRS; root motion reports sampled root translation deltas and does not mutate
scene transforms automatically. Notify delivery uses half-open advance intervals, including loop
wraps, and is ordered by traversal time then authored order.

Remaining issue #32 work includes runtime asset/resource integration, montages, curves, sync groups,
Anim LOD/performance instrumentation, an authored graph-driven character acceptance scene, and the
animation asset/graph editors. Human review is requested for the standalone asset boundary, schema,
root-motion contract, and deterministic event ordering.

## Verification plan

Focused runtime tests cover clip sampling and CPU deformation compatibility, deterministic 1D blended
poses, state transition crossfade timing, looping notify boundaries/order, opt-in root motion, shared
versioned `.fpanim` round-trip, and invalid unknown clip/cycle/parameter diagnostics. Debug and
Release CTest, formatting, and diff checks are required. No GPU/manual visual check is implied by
pose-runtime tests.
