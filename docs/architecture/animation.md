# Animation graph runtime

## Data and ownership

The existing `AnimationComponent` remains the opt-in single-clip configuration. Graph playback is a
separate opt-in runtime path represented by a version-1 `.fpanim` source document. The document
contains named clip/blend/layer nodes, typed float/bool parameters, states, conditional transitions,
and named clip-time notifies. Clip names resolve against the caller-provided skeletal Mesh snapshot;
the current first slice does not register graphs with ResourceManager or add graph selection to the
Blueprint Inspector.

`animation::GraphPlayer` retains its immutable Mesh snapshot and owns transient parameter values,
per-clip notify clocks, state selection, crossfade progress, and playback time. It returns local-joint `Pose` values, deterministic notify
names, and opt-in root-motion deltas. Graphs are validated against their Mesh before construction;
missing clips/nodes/parameters, cycles, invalid blend ranges, out-of-range masks, and malformed
transitions fail with structured diagnostics. `.fpanim` version negotiation uses the shared
`scene::migrateVersionedDocument` pipeline and loading does not rewrite source files.

The caller can send the returned pose through `deformPose`, which preserves the M4 CPU skinning path
and engine-owned vertex boundary. Existing `AnimationSystem` clip playback and `deformMesh` behavior
remain available without graph data. No renderer types, GPU skinning, or graph-editor code belongs in
this module.

## First-slice limits

Blending is local TRS interpolation. Layer nodes provide masked override or additive translation/scale
composition. Graph playback is synchronous and deterministic; no job scheduler, sync groups, montage,
curve, IK, retargeting, compression, Anim LOD or profiling interface is introduced. ResourceManager
identity/reload, Blueprint graph assignment, editor UI and a graph-driven starter character remain
follow-up work. The waving banner continues to use its authored clip-only component.
