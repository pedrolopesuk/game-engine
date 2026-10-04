# Current runtime boundaries

`projects/fps-sandbox/main.cpp` owns process exit policy and borrowed argv views. It delegates
validation to `engine/core/command-line.*`, then runs the core lifecycle in `application.*`.
Information-only commands return without service initialization. Unknown/duplicate/missing
options fail before logging or file creation. Parsed paths own their storage.

`fps_core` has no platform, renderer, world, gameplay, editor or AI dependency. `fps_application`
links core and the lower-level `fps_platform` window implementation; main links that application
target. It now also links `fps_renderer`, whose public API contains engine types only. Native
SDL access is confined to the internal `window-native.hpp` bridge and renderer/platform/tests.
`fps_resources` also uses SDL privately for image IO/decoding, without accessing native windows.
`Log` owns a
non-registered synchronous spdlog logger. It always logs to stdout and optionally appends to
a file. No global logger initialization/reset is required. Sink errors propagate; startup
failure unwinds RAII resources and main reports a subsystem-specific error to stderr.
Successful shutdown explicitly flushes logs before releasing the logger. Nothing uploads logs.

Current data flow: argv → validated ApplicationOptions → local Log → RAII SDL video/window
→ Vulkan renderer (unless explicit `--no-render`) → event/input/render loop until close/quit or
`--frames` limit → GPU completion/resource destruction → window/video destruction → log
flush → process exit. CTest uses dummy video; a separate opt-in check uses the native desktop.
Core tests still initialize logging without any window or scene.

Logging is searchable text with timestamp, level, subsystem and event fields, not a JSON
telemetry format. Only engine-authored messages enter field output. Future user data needs
escaping/schema validation before becoming structured fields. No hidden singleton/service graph,
plugin ABI, configuration-file parser or event bus is introduced for this slice.

## SDL window boundary

`Window` is the single main-thread owner of the SDL event queue. Its PImpl owns a video-subsystem
reference and native window; member RAII releases video if window creation fails, and destruction
releases window before video. Resize, focus, minimize/restore and close events are translated to
engine event values. Other windows' events are ignored. A null event marks the end of a poll cycle;
new events are pumped by the next application iteration. The idle loop sleeps for 16 ms to avoid
busy-spinning; this is not simulation timing or a rendering rate guarantee.

## Action input and timing

Core defines engine-owned actions/buttons and a pure InputState. Platform maps physical SDL
scancodes and mouse buttons to those values. `beginFrame` clears transitions/motion while held
state survives; focus loss resets held/pressed/motion and releases actions. Mouse deltas are
accumulated only in relative capture mode. Tab toggles once per press, with duplicate keydown
events suppressed until release; focus loss also clears the toggle latch. Esc releases capture; unavailable capture
is reported, and failure to release on focus loss exits through RAII rather than keeping input live.

CLI bindings are validated once, then passed into Window/InputState. No persisted format exists
yet. FrameClock uses steady_clock; FrameTiming retains 120 real samples plus a separately clamped
250 ms delta. Title diagnostics update every quarter-second. No simulation owns this input yet;
fixed-step command/transition consumption must be defined before physics/gameplay integration.

## Mesh/camera slice

Core Camera/Mat4 values use right-handed meters, +Y up, -Z forward, radians, column-major matrices
and column vectors. Vulkan projection maps near/far to 0/1 and flips Y for positive-height viewports.
Camera/aspect/clip/controls data is validated. The preview mover is presentation-only, variable-delta
and collision-free; it does not become authoritative player movement. Diagonals are normalized and
mouse counts are not delta-scaled. App input produces Camera data consumed by the renderer.

A startup-uploaded cube contains face-specific normals, UVs and 16-bit indices. Six draws use translated
positive-scaled models and 96-byte MVP/tint/UV-scale push constants. Axis-aligned scaling preserves the face
normal directions used by the simple fixed directional/ambient lighting; arbitrary object rotations
and normal matrices are not implemented. Backface culling is disabled for this initial proof scene.

`glslc` compiles original GLSL at build time. The engine loads bounded/aligned SPIR-V from the EXE's
`shaders` folder and checks magic/read errors before module creation. Shaders/modules/layout/mesh
live for the device; graphics pipeline, framebuffers and depth resources live for the swapchain.
Depth reuse is synchronized against prior early/late depth writes, including the layout transition
on the next render pass. Core/synchronization validation exposed and verified the initial hazard fix.

## M1 texture/material ownership

Original version-1 checker JSON is source data; a deterministic Python build command produces the
standard BMP in ignored build output, executable-relatively under `assets`. No external art or new
decoder library is required. Source versions other than 1 are rejected; no automatic migration/overwrite
of source data occurs. Generated BMP and SPIR-V accompany the EXE in CI artifacts.

`fps_resources::loadBitmap` canonicalizes the existing supplied root and candidate path (including
symlinks), requires containment by complete path components, and rejects rooted paths. Files are
bounded to 16 MiB and dimensions inspected before SDL allocates, capped at 2048 per axis. The narrow
format is uncompressed 24/32-bit BMP with Windows DIB headers; SDL decodes and converts pixels to
owned top-down RGBA8 sRGB data with tightly packed rows. File bytes and SDL surfaces are temporary.
The OS resolves case/normalization through canonical paths; component comparison is conservative
and can reject differently cased aliases. General project manifests/caches/reload handles are deferred.

The renderer stages pixels in coherent host memory, copies once into an optimal/device-local
RGBA8 sRGB image, and barriers UNDEFINED → TRANSFER_DST → SHADER_READ_ONLY on the graphics queue.
A dedicated startup fence confirms completion before staging resources are freed. These temporary
resources are owned even across partial initialization failure and cleanup waits for device completion.
The first frame resets the upload command buffer before using it for rendering. A repeating nearest
sampler, image view, descriptor layout/pool/set and texture live for the device; swapchain recreation
only rebuilds attachment/pipeline resources. Six draws share the descriptor, with independent tint and
UV tiling (floor 8, objects 1); shader sampling converts sRGB to linear before lighting/tint multiplication.
The sRGB swapchain converts output for display on the validated surface format. No mipmap, anisotropic
filter, alpha blending or PBR claim is made. RGB tint/opaque rendering is the implemented material.

## Next boundary

M1 local scene delivery/exit criteria are verified. Gameplay will use engine actions, not SDL events. Simulation
will use an explicit fixed accumulator, separate from rendering; no simulation exists yet.

## Vulkan backend ownership and synchronization

The thin `Renderer` PImpl contains all Vulkan types/function pointers. It uses SDL's installed
loader and creates a surface from the implementation-only window bridge. No SDK import library,
SDL renderer, universal backend factory, network client or provider dependency is introduced.

Each of two frame slots owns its command buffer, acquisition semaphore and fence. Frame fences
are waited before command reuse and reset only after successful acquire/recording. Each swapchain
image owns its presentation semaphore, so render completion is not reused while presentation
still references it. Graphics and presentation can share a family; separate families use concurrent
swapchain sharing. Only the unified-family RTX 5070 case is hardware-validated so far.

A color/depth render pass clears attachments, draws the primitive scene and transitions color
to presentation. The scene pipeline uses depth test/write with LESS. No per-frame GPU
objects are allocated; swapchain objects are allocated at initialization/recreation. Recreation
waits for device idle before destroying dependent framebuffers/views/semaphores/render pass and
swapchain, graphics pipeline and per-image depth allocations. This synchronous path favors
correctness over resize latency. Mesh and shader resources are released after GPU completion.

Minimized/zero-sized surfaces skip acquisition; out-of-date/suboptimal results request recreation.
Hard GPU/loader failures are actionable exceptions, not silent fallback. Explicit finish checks
device completion and validation errors before success; no-throw cleanup also unwinds partial
initialization. Device resources die before surface/debug messenger/instance, then the SDL window.

Validation warnings/errors pass through the logging facade with quoted, flattened message fields;
callback exceptions are caught rather than crossing the Vulkan C API. Core and synchronization
checks are enabled when their SDK layer/extensions are present. Strict GPU tests require both.
