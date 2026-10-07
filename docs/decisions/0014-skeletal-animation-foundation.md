# ADR 0014: Bounded skeletal animation foundation

- Date: 2026-10-06
- Status: Implemented foundation; bounded constraints retained
- Owner: FPS Engine project

## Context

M4.4 extends the existing project-scoped Mesh resource, cgltf importer, Blueprint composition,
stable-id Scene, editor Play runtime and indexed renderer path with the smallest reusable skeletal
animation consumer. Static `.fpsmesh` assets and all M4-VS1 project/editor behavior must remain valid.

## Decision

- Keep `ResourceKind::Mesh`; skeletons, skin bindings and named clips are typed members of `Mesh`.
- `.fpsmesh` version 2 appends skeleton/hierarchy, inverse bind, four-influence skin, and clip/channel
  data. The version-1 reader remains supported without rewriting old assets.
- Extend private cgltf import. The bounded supported model is one active skinned mesh node and skin,
  at most 256 retained hierarchy nodes, `JOINTS_0` / `WEIGHTS_0`, and at most four influences.
  Retained joints preserve parent hierarchy and inverse bind matrices. Named tracks support translation,
  rotation and scale with LINEAR or STEP sampling. Unsupported extensions, additional joint sets,
  morph weights, cubic spline, mixed/multiple mesh skins and sparse/compressed accessors fail clearly.
- Add a closed `AnimationComponent` to a GameObjectBlueprint with clip name, playback speed and loop.
  Resource resolution verifies the selected clip against its referenced skeletal Mesh resource.
- Playback time/state is transient in `AnimationSystem`, indexed by stable Scene entity ID, and advances
  only with explicit delta time. It is never scene/Blueprint serialized.
- Evaluate rotation with quaternion interpolation and skin on CPU. Renderer-facing APIs accept engine
  vertex values only; Vulkan stays private. Static rendering remains unchanged; no GPU skinning.
- The Blueprint Inspector reports joint/clip metadata and selects a named clip. Existing Play/Pause/Stop
  owns runtime playback lifecycle. The project includes an original tiny waving banner consumer.

## Consequences and limits

The current renderer uses entity-specific persistent GPU vertex/index buffers for CPU-deformed results.
Updates wait for device idle for correctness in this small CPU-skinning path; this is not a performance
claim. There are no animation graphs, blend trees, root motion, events, IK, retargeting, timeline tools,
compression, GPU skinning or network policy. Multiple active skins/mesh nodes and more than four vertex
influences are not imported.

## Verification

`editor.assets` exercises v1 loading, v2 static/skeletal cook-reload, glTF hierarchy/skin/clip import,
invalid clip selection and Blueprint resolution. `gameplay.animation` covers LINEAR/STEP and quaternion
sampling, looping, independent stable-ID playback and CPU deformation. `integration.starter-project`
checks the original banner asset and visible deformation. Strict `integration.renderer` uses Vulkan
core and synchronization validation while drawing CPU-skinned vertices and selection hulls. Native
editor Play/Pause/Resume/Stop on the project starter scene validates runtime/editor integration.
