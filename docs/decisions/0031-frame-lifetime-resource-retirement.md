# ADR 0031: Frame-lifetime resource retirement (render graph groundwork)

- Date: 2026-10-07
- Status: Proposed - needs human review
- Owner: FPS Engine project
- Roadmap: issue #24 "Renderer architecture: render graph, resource & shader systems" (first slice)

## Context

The Vulkan renderer records one forward render pass per frame with two frames in flight. Several
per-frame paths protected GPU resource lifetimes with `vkDeviceWaitIdle`: every CPU-skinned vertex
update, animated-override replacement/removal, imported-mesh revision reloads and UI buffer growth.
A full-device stall per animated frame serializes CPU and GPU and was recorded as a known limit of
M4.4. A render graph also needs a way to release transient and replaced resources safely, so this
lifetime model is a prerequisite rather than a side task.

## Decision

1. **Submission tracking.** Each frame submission receives a monotonically increasing index stored
   per frame slot. After `vkWaitForFences` on a slot, `completedFrames` advances to that slot's
   index. A fence signal covers its batch and all batches submitted earlier on the same queue, so
   every submission up to that index is complete.
2. **Deferred release.** `retireBuffer` releases immediately when no submission is outstanding,
   otherwise queues the buffer/memory with `releaseAfter = submittedFrames`. Queued entries are
   released when `completedFrames >= releaseAfter`. Device-idle points (asset-root change, shutdown)
   flush the queue. If queuing fails (host OOM) the code falls back to a correct idle-wait release.
3. **Per-slot CPU-skinned buffers.** An animated override owns one vertex/index/hull buffer per frame
   slot. `setAnimatedMesh` only stages vertices and marks every slot stale; `render()` uploads into the
   current slot's buffer right after that slot's fence wait, and `drawScene` binds the current slot.
4. **UI buffer growth** destroys the slot-owned buffers directly: they are only reachable from the
   slot whose fence was just waited.
5. **Imported texture hot-reload** retires the previous image, view, memory and descriptor set
   through the same queue. The material descriptor pool reserves 128 extra sets so a burst of
   reloads cannot exhaust it while old sets wait for in-flight frames.
6. **Observability.** `RendererStats::deviceIdleWaits` counts remaining non-shutdown stalls (UI texture upload, swapchain recreation, asset-root change);
   `RendererStats::deferredReleases` counts deferred buffer releases.

7. **Frame graph core.** `engine/renderer/frame-graph.hpp` (library `fps_frame_graph`, no Vulkan
   types) declares per-frame resources and passes with read/write usages and engine-level states.
   `compile()` orders passes by data dependencies (stable with declaration order; dependencies only
   point backwards so cycles cannot be expressed), culls passes whose output is never consumed
   (side-effect passes and writers of imported resources are roots), rejects reads of unwritten
   transients and malformed usages, derives per-pass state transitions (including same-state
   write hazards) plus final transitions for imported resources, and reports transient lifetimes.
   The renderer builds a graph every frame (scene, HUD, optional editor UI) and executes it;
   because these passes share one `VkRenderPass`, its attachment ops/layouts realize the compiled
   transitions. `RendererStats::framePasses` reports the executed pass count.

8. **First multi-pass frame.** The scene render pass (scene, HUD, editor UI) now targets an
   offscreen color image per swapchain image (swapchain format, color-attachment + sampled; the
   driver must support both, else an actionable error). A `composite` pass reads it and writes the
   swapchain image through a dedicated present render pass and a fullscreen-triangle `texelFetch`
   copy (exact 1:1, no filtering; sRGB decode/encode round-trips 8-bit values). The frame graph's
   compiled `color-attachment -> shader-read` transition for the scene color is recorded as an
   explicit `vkCmdPipelineBarrier` via an engine-state -> Vulkan layout/access/stage mapping;
   backbuffer transitions are realized by the present render pass. `RendererStats::graphBarriers`
   counts recorded graph barriers. This is the hook for post-processing passes.

## Alternatives considered

- **Keep `vkDeviceWaitIdle`** - simplest but stalls every animated frame.
- **Timeline semaphores** - cleaner counters, but require Vulkan 1.2 or an extension; the engine
  targets Vulkan 1.1 today. The submission index model maps directly onto timeline semaphores later.
- **VMA / sub-allocation** - orthogonal; deferred to a later slice with its own dependency review.
- **Full render graph with automatic Vulkan barriers now** - deferred: with a single forward render
  pass there is nothing for automatic barriers to do yet; the graph core and its consumer land first.

## Consequences

- CPU-skinned meshes use `framesInFlight` times the GPU memory of a single copy (bounded by the
  existing 256 MiB imported-mesh budget, which now accounts for all slots).
- The editor UI font texture upload still waits for the device (rare, one-time).
- Strict GPU tests assert zero device-idle waits across 24 animated update frames and across an
  override replace while frames are in flight, under validation and synchronization validation.

## Remaining for issue #24

Transient resource allocation/aliasing from the computed lifetimes, GPU memory sub-allocation decision, shader permutation/cache, splitting
`renderer.cpp` into cohesive translation units, multithreaded recording.
