# Current runtime boundaries

`projects/fps-sandbox/main.cpp` owns process exit policy and borrowed argv views. It delegates
validation to `engine/core/command-line.*`, then runs project composition in
`projects/fps-sandbox/application.cpp` (engine-owned lifecycle declaration remains in `application.hpp`).
Information-only commands return without service initialization. Unknown/duplicate/missing
options fail before logging or file creation. Parsed paths own their storage.

`fps_core` has no platform, renderer, world, gameplay, editor or AI dependency. `fps_application`
links core and the lower-level `fps_platform` window implementation; main links that application
target. The sandbox composition also links `fps_renderer` and `fps_player`; core library does not
depend on gameplay or physics. The renderer public API contains engine types only. Native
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

## Math and camera presentation

Core Camera/Mat4 values use right-handed meters, +Y up, -Z forward, radians, column-major matrices
and column vectors. Vulkan projection maps near/far to 0/1 and flips Y for positive-height viewports.
Camera/aspect/clip/controls data is validated. The earlier preview translation helper remains a CPU
math test consumer; the FPS player calls it with zero movement delta for presentation look only.
Physical translation now comes from fixed-step Jolt state. Mouse counts are not delta-scaled.

A startup-uploaded cube contains face-specific normals, UVs and 16-bit indices. Ten draws use translated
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
only rebuilds attachment/pipeline resources. Ten draws share the descriptor, with independent tint and
UV tiling (floor 8, objects 1, walls 4); shader sampling converts sRGB to linear before lighting/tint multiplication.
The sRGB swapchain converts output for display on the validated surface format. No mipmap, anisotropic
filter, alpha blending or PBR claim is made. RGB tint/opaque rendering is the implemented material.

## Task 6 physics/player boundary

`engine/scene/arena.hpp` is original immutable arena data, consumed by rendering and static Jolt box
creation. Full extents/centers are shared: floor, five objects, four perimeter walls. It is not an
ECS or scene serializer. `fps_physics::World` owns one PhysicsSystem, a virtual standing capsule, bodies,
4 MiB temporary allocator and a single-thread job system. Engine vectors/settings/state cross its PImpl;
Jolt types never do. Static/query collision layers enable character queries and exclude static-static pairs.
The capsule is translated so its reference is feet; +Y meters match renderer math directly.

Every World explicitly leases Jolt's unavoidable process-global allocator/factory/type registration.
The lease is initialized first and released after all Jolt objects; a mutex/count protects registration
across overlapping worlds. The last lease unregisters types, destroys the factory and restores trace
callback. An externally owned factory is rejected. World teardown removes/destroys bodies; partial
construction unwinds members. Trace uses C stderr output; project logs expose init/shutdown/errors.

`fps_player` owns intent, tuning, physics world and presentation. Startup reads required version-1
player.cfg inside the canonical asset root with bounded reads and strict fields/ranges. The default
feet spawn is (0,0,3), eye 1.6 m, capsule height 1.8 m/radius .3 m. Speed and jump/gravity/sensitivity/
inversion are runtime data. No raw C++ state is serialized. Source cfg is copied as a build asset.

Core FixedStepper consumes clamped real deltas, creates fixed 1/60 s tick counts, retains fractional
alpha and drops/logs excess whole ticks after an eight-tick budget. No tick uses render dt. Held planar
intent is normalized and rotated by look yaw each tick; immediate velocity response is the explicit
ground/air acceleration policy. Jump/reset press commands survive zero-tick frames, execute at most
once, and are cancelled on focus loss. Airborne jump attempts are consumed, not queued until landing.
Gravity is integrated into capsule velocity and Jolt solves contacts. Ground state and non-upward
velocity gate jumping. Step-up climbing is disabled; short floor stick is retained.

Presentation linearly interpolates prior/current feet with accumulator alpha, then adds eye height;
yaw/pitch apply current captured mouse counts once outside simulation. F reset restores position,
velocity and view on a tick; feet below -20 m reset too. Unfocused/minimized frames stop input but
continue gravity within the same catch-up budget. This is single-player local state, not a networking
implementation. Debug title publishes physical feet/velocity/grounded/ticks separately from camera.

## Task 7 hitscan combat boundary

`fps_physics::World::raycast` uses the Jolt narrow-phase query with the character query layer; it
returns the nearest hit distance and the collided body's target id (0 = world geometry). A body
lock reads user data; no Jolt types cross the PImpl. Targets are static bodies on a target layer
that the player query also collides with, created from the same `scene::arenaTargets` data the
renderer draws.

`fps_gameplay::Combat` owns weapon config/state and target health and advances one fixed tick at a
time. Cadence compares remaining cooldown (not wall time); ammo decrements per shot; reload is
manual or triggered by firing empty and transfers `min(missing, reserve)`. Damage applies once per
valid target hit and death is idempotent. Shots use the interpolated eye origin and yaw/pitch aim,
so combat shares the movement tick. `Player` owns `Combat` and buffers reload press commands like
jump/reset, clearing them on focus loss.

The renderer adds a small screen-space overlay pipeline (no vertex buffer; `gl_VertexIndex` quad,
32-byte push constant, depth test off) drawing a crosshair and a hit-marker variant. Per-target tint
overrides let the app show damage; `setHud`/`setTargetTints` are the only new renderer inputs and
contain engine types only. Weapon config loading mirrors the player config policy (canonical root,
bounded read, strict version/fields/ranges).

Limitations: no spread/recoil/falloff/penetration, no weapon switching, no hit regions, targets are
static boards, and HUD text/health bars are not drawn (values are numeric in the title). Native
input automation remains blocked by Windows foreground focus; manual firing/reload confirmation is
required. No M3 editor or multiplayer work is introduced.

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

## M3 scene hierarchy and editor Play composition

Scene v4 entities store stable parent ids (0=root) and local TRS. `Scene::worldTransform` composes
ancestor matrices, checks representability, and returns world TRS; `worldEntities` returns standalone
world-space copies with stable entity/target ids. Editor rendering, picking, gizmos, camera framing,
collision overlays and Play initialization consume these resolved copies. Runtime span-based
constructors consume world-space entities rather than owning an authored hierarchy. No editor types
or library matrix types enter engine/gameplay public interfaces. See ADR 0009 for shear rejection,
keep-world reparenting, deletion and format migration.

Editor Play loads required player/weapon configs from the executable-relative asset root on each
start, builds a candidate Player over resolved authored colliders, and publishes runtime state only
after successful initialization. Missing/bad tuning reports in Output Log without changing the edit
document; retry reloads the files. Stop discards the runtime copy. HUD reload progress shares the
loaded weapon duration. Assets are immutable during an active session; this is per-session reload,
not live simulation hot reload.

Authored-scene dirty tracking is separate from the Play runtime copy. A dirty Load/window-close routes
through Save/Discard/Cancel; Save commits before continuing, Discard continues without writing, and
Cancel retains the document. Runtime Play/Stop never dirties or overwrites authored state.

## M3 runtime-asset browser boundary

The Content Drawer model is editor-only (`projects/fps-editor/asset-browser.hpp`). It browses runtime
assets and linked roots; canonical-path checks reject external file symlinks, directory symlinks are
not followed and scans are bounded. Linked folders persist in editor preferences, never in scenes.
BMP/PNG/JPEG, scene, player/weapon configuration and static glTF/GLB validation use the real loaders; corrupt
or unsupported formats never claim success.

cgltf is private to `fps_resources`. The importer confines external buffers to the selected source
root, bakes active-scene node transforms and converts static triangle geometry into engine-owned
vertices/indices. It cooks to a deterministic versioned `.fpsmesh` under project assets; Scene v5
stores only a project-relative reference. Renderer PImpl reads/validates that cooked asset and caches
GPU vertex/index buffers (64 MiB per mesh, 256 MiB total cache limit), including a reversed triangle
index list for selected open/thin model hulls. No cgltf/Vulkan types cross renderer, scene or gameplay
APIs. The Player consumes authored bounding-box colliders, not exact imported triangles. BMP/PNG/JPEG
textures can be content-address copied into project imports, assigned to an Entity (scene v6), and
uploaded into a cached sRGB image/descriptor material. The current material pipeline applies actor tint
and UV tiling. One shared opaque glTF base-color factor/external image is imported when possible;
embedded/multiple/advanced materials and animated/skinned assets remain unsupported. The editor's
24×24 image/model previews are CPU-generated on a cancellable worker; GPU texture ownership remains in
the renderer.

The editor's version-1 `.fpsproj` manifest records project-relative asset and startup-scene paths.
Opening a project validates its scene and asset root before switching renderer/browser roots. Save As
updates the active project's scene reference. Dirty scene switches/exits use Save/Discard/Cancel, and
Inspector edits use actual scene snapshots for Undo/Redo and saved-state comparison.
