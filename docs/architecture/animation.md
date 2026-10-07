# Animation graph runtime

## Data and ownership

`AnimationComponent` contains the existing clip/speed/loop fields plus an optional `graphResource`.
An empty graph path retains original single-clip behavior. A project-relative `.fpanim` assignment
takes precedence over clip fields. The graph is a separate version-1 source document. The document
contains named clip/blend/layer nodes, typed float/bool parameters, states, conditional transitions,
and named clip-time notifies. Clip names resolve against the caller-provided skeletal Mesh snapshot.
ResourceManager provides stable `animgraph://` identity, source snapshots, reload and diagnostics;
Blueprint dependencies retain graph references. The Inspector validates graph data against the
selected skeletal mesh.

`animation::GraphPlayer` retains its immutable Mesh snapshot and owns transient parameter values,
per-clip notify clocks, state selection, crossfade progress, and playback time. It returns local-joint `Pose` values, deterministic notify
names, and opt-in root-motion deltas. Graphs are validated against their Mesh before construction;
missing clips/nodes/parameters, cycles, invalid blend ranges, out-of-range masks, and malformed
transitions fail with structured diagnostics. `.fpanim` version negotiation uses the shared
`scene::migrateVersionedDocument` pipeline and loading does not rewrite source files.

`AnimationSystem` owns either a clip playback or `GraphPlayer` for each stable entity id. Graph pose
output feeds `deformPose`, preserving the CPU skinning path and engine-owned vertex boundary. Both
editor Play and sandbox select graph playback when assigned; otherwise the prior clip path is unchanged.
No renderer types, GPU skinning, or graph-editor code belongs in this module.

## First-slice limits

Blending is local TRS interpolation. Layer nodes provide masked override or additive translation/scale
composition. Graph playback is synchronous and deterministic; no job scheduler, sync groups, montage,
curve, IK, retargeting, compression, Anim LOD or profiling interface is introduced. The waving banner
continues to use its authored clip-only component. See ADR 0035 for assignment, snapshot ownership,
picker validation and compatibility policy.
