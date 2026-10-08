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
The executable composition layer explicitly registers static module descriptors before startup; see
`docs/architecture/modules.md` for contribution and runtime/editor link boundaries.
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
and can reject differently cased aliases. General project manifests/caches/reload handles were
outside the original M1 texture slice; M3 introduced `.fpsproj` and M4.1 adds the resource manager.

The renderer stages pixels in coherent host memory, copies once into an optimal/device-local
RGBA8 sRGB image, and barriers UNDEFINED → TRANSFER_DST → SHADER_READ_ONLY on the graphics queue.
A dedicated startup fence confirms completion before staging resources are freed. These temporary
resources are owned even across partial initialization failure and cleanup waits for device completion.
The first frame resets the upload command buffer before using it for rendering. A repeating nearest
sampler, image view, descriptor layout/pool/set and texture live for the device; swapchain recreation
only rebuilds attachment/pipeline resources. Draws share the descriptor and per-entity tint. Scene
materials use a world-space triplanar projection whose scale is independent of entity dimensions and
mesh UVs; the Kenney prototype grids repeat every eight meters to keep their eight subdivisions near
one-meter squares. Shader sampling converts sRGB to linear before lighting/tint multiplication.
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

## M3 asset pipeline and M4.1 resource lifecycle

The Content Drawer model is editor-only (`projects/fps-editor/asset-browser.hpp`). It browses project
assets and explicitly linked import-source folders; canonical-path checks reject external file
symlinks, directory symlinks are not followed and scans are bounded. Linked folders persist in editor
preferences, never in project/scene resource identity. BMP/PNG/JPEG, scene, player/weapon
configuration and static glTF/GLB validation use the real loaders; corrupt or unsupported formats
never claim success.

cgltf is private to `fps_resources`. The importer confines external buffers to the selected source
root, bakes active-scene node transforms and converts static triangle geometry into engine-owned
vertices/indices. It cooks to a deterministic versioned `.fpsmesh` under project assets; Scene v5
stores only a project-relative reference. BMP/PNG/JPEG textures can be content-address copied into
project imports, assigned to an Entity (scene v6), and rendered through the existing sRGB
texture/descriptor path. The current material pipeline applies actor tint and UV tiling. One shared
opaque glTF base-color factor/external image is imported when possible; embedded/multiple/advanced
materials remain unsupported. The M4.4 cgltf extension handles one bounded skeletal mesh, skin and
named LINEAR/STEP animation clips; see ADR 0014 below. The Player consumes authored
bounding-box colliders, not exact imported triangles. The editor's 24×24 image/model previews are
CPU-generated on a cancellable worker; previews do not become runtime resources.

`engine/resources/resource-manager.*` is the M4.1 engine-owned CPU resource boundary for real image
and mesh consumers, including M4.4 skeletal data. Each manager is scoped to one canonical project asset root. A stable ID is
the resource kind plus a normalized project-relative path (`image://...` or `mesh://...`); the
absolute root is manager context, not serialized identity. Scene v6 continues to serialize the
project-relative runtime path, from which the manager reconstructs the same ID after application
restart. Source files in `assets/` and imported/runtime outputs in `assets/imports/` therefore have
separate path identities. Linked folders remain explicit editor import sources; their absolute paths
are preferences only. Importing an identical source through the content-addressed importer reuses the
same imported path/ID. Changed bytes produce a new imported ID while existing scene references keep
resolving to their immutable prior output.

The manager exposes Missing, Loading, Ready and Failed transitions with operation-specific
diagnostics, revision numbers and immutable shared snapshots. A caller may keep an old snapshot while
the manager reloads; it remains valid and is never a borrowed pointer into the cache. Image/mesh CPU
data is cached once per manager/ID, with a 256 MiB/512-resident-entry manager bound; explicit unload
drops the manager's ownership while existing snapshots remain alive. Requests compare file size and
last-write time; Reload forces a read when a tool needs to detect edits that preserve both metadata
values. Synchronous loading keeps current editor/runtime startup behavior and does not add streaming.

The active scene resource graph links an entity's mesh resource to its assigned material texture.
`Renderer::setScenario` rebuilds those edges after scene/project changes; reloading a texture
invalidates/reloads its dependents, and cycles are rejected. Static glTF source meshes expose
root-relative external buffer dependencies, whose stamps also participate in reload detection. The
renderer keeps separate bounded GPU caches (64 MiB per mesh, 256 MiB/128 textures); each GPU entry
tracks the CPU resource revision. On a revision change the renderer waits for in-flight work, replaces
the corresponding GPU buffers/image, and preserves the resource ID and existing scene references.
Changing project root clears old-project GPU caches and resets the manager scope. Vulkan and cgltf
types remain private to their current modules.

## M4.4 animation boundary

`resources::Mesh` owns typed skeleton hierarchy, inverse binds, four-influence vertex skinning and
clip channels. `.fpsmesh` v1 is static-compatible; v2 carries the optional skeletal/clip extension.
`scene::AnimationComponent` is Blueprint-authored data only (clip, speed, loop); Scene serializes only
the Blueprint reference and does not persist animation time. `animation::AnimationSystem` owns explicit
delta-time playback keyed by stable Scene entity ID, samples translation/scale linearly or by STEP,
uses quaternion interpolation for rotations, builds skin matrices and returns CPU-deformed vertices.
The renderer accepts those vertices through an engine-typed API and retains entity-specific GPU
buffers; Vulkan remains private. Editor and sandbox Play/Pause/Stop govern transient playback
instances. The importer bounds one active skinned mesh/skin, 256 hierarchy joints, and LINEAR/STEP
translation/rotation/scale animation; blending, root motion and GPU skinning are not implemented.

## M4.5 audio boundary

`fps_audio` is an engine-owned static subsystem. Its public API contains engine clips, positions,
gains, listeners and generation-checked playback handles; miniaudio is confined to a private device
backend. ResourceManager-owned `AudioClip` snapshots hold decoded PCM16 mono WAV samples, so callbacks
never access files or decoders. The callback mixes a fixed 32-voice array under a non-blocking
try-lock and leaves sample snapshot release to main-thread recycling. Device failure and explicit
disablement return diagnostics without blocking the rest of the engine; `--no-render` disables device
acquisition for process/headless tests.

The sandbox/editor application maps `CombatEvents.shots` to one-shot playback and starts resolved
emitters by stable entity ID; Pause and Stop control transient handles. Spatial calculations use
right-handed meters (+Y up, -Z forward), inverse-distance attenuation and equal-power stereo panning.
See `docs/architecture/audio.md`.

## M4.6 navigation boundary

`fps_navigation` consumes engine-owned `.fpsnav` ResourceManager snapshots. Recast baking converts
resolved static collision-enabled box colliders to a single Detour tile; Detour path-query results and
fixed-step waypoint following expose only engine vectors/status values. Recast/Detour stay private to
the module. The editor bakes the current in-memory scene to a separate project resource and draws its
stored triangle soup; the optional sandbox overlay loads the project's `navigation/<scene-path>.fpsnav`
and displays it during runtime. Source-signature mismatch is reported as stale in the editor and
prevents the sandbox from presenting stale debug geometry. Missing nav data does not affect normal
gameplay startup. This is static single-agent navigation, not an AI bot or crowd solution.

The editor's version-1 `.fpsproj` manifest records project-relative asset and startup-scene paths.
Opening a project validates its scene and asset root before switching renderer/browser roots. Save As
updates the active project's scene reference. Dirty scene switches/exits use Save/Discard/Cancel, and
Inspector edits use actual scene snapshots for Undo/Redo and saved-state comparison.

## M4.8 Windows sandbox package

`scripts/package.cmd [windows-debug|windows-release] [output-directory]` stages `fps_sandbox.exe`,
the six compiled SPIR-V shaders, the generated checker texture and a copy of the build-tree starter
project. It runs the small `fps_package_nav` build tool against that staged copy; the tool resolves
the authored scene's Blueprint colliders and writes the versioned `assets/navigation/scenes/`
`.fpsnav` resource. The source project and editor are not package inputs at runtime, and the runtime
continues to resolve its project by the executable-relative `starter-project/starter.fpsproj` path.
Project/scene/asset references remain relative. Re-running the command replaces only a directory
previously marked as an FPS package; it refuses arbitrary existing output directories.

SDL3, Jolt, miniaudio and Recast/Detour are statically linked in this build. The package includes no
editor executable or ImGui library. On Release builds the packager inspects PE imports and includes
the required redistributable MSVC CRT DLLs from the installed toolchain; Windows system components
and Vulkan drivers remain machine-provided. Debug CRTs are development-only and are not copied, so
Release is the distributable configuration. The clean-machine checklist in `docs/agent/status.md`
records validation requirements. `--no-render`
still initializes SDL and loads/logs the packaged project and scene, while skipping renderer-only
resource consumers. Missing manifest, asset directory or startup scene errors identify the expected
packaged path. This is a relocatable loose-file distribution only: no cooking, archive, installer,
patching, or crash service is added.

## M4.1 project resource identity and lifecycle

`engine/resources/resource-manager.*` supplies the synchronous CPU resource cache used by the renderer
and editor. A `ResourceId` is the resource kind plus a normalized project-relative asset path, for
example `image://imports/texture-<content-hash>.png` or
`mesh://imports/model-<content-hash>.fpsmesh`. IDs are scoped to the manager's canonical project
asset root; the absolute root is not part of serialized identity. Existing scene formats continue
storing relative asset paths and reconstruct the same ID after scene reload, application restart, or
project relocation.

M3 importers remain the source-to-runtime boundary. Resources outside `imports/` are project source
files; cooked `.fpsmesh` and content-addressed imported images are runtime resources. Identical
reimports reuse the same content-addressed path. Different bytes create a new runtime ID without
overwriting the previous asset, so existing scenes keep a valid reference until explicitly updated.
The version-1 `.fps-resource-index` stores importer provenance and persistent imported dependencies;
source references use project-relative `project://` URIs or a linked-folder alias plus relative path
(`source://`), never an absolute machine path. M3 linked-folder preferences continue to hold the
user-selected source root separately from project/scene references.

The manager exposes Missing, Loading, Ready and Failed states, revision numbers, structured failure
codes/actions, and a bounded transition history. Loading is synchronous in this slice, so the
Loading transition is observable in the recorded transition sequence while callers receive the
completed state. `ResourceSnapshot<T>` owns `shared_ptr<const T>` data: reloading or evicting the
manager's entry cannot dangle an outstanding view. The cache is capped at 256 MiB and 512 resident
resources; unload drops the manager's ownership while retaining the stable ID for a later request.

File size and modification time are checked on requests/Refresh; explicit Reload forces an importer
read when a source tool preserves both metadata values. A successful revision change propagates
through dependency edges. The persistent graph records importer dependencies, while scene mesh/image
pairs rebuild active material dependencies on scenario/project load. Static glTF mesh resources also
report root-relative external buffer files, so their changes invalidate the mesh. Cycles are rejected.
The current real dependency consumers are static meshes and their material images; this is not a
general material graph or streaming scheduler.

The Renderer consumes ResourceManager snapshots for CPU mesh/image data and keeps a separate bounded
GPU cache. Each GPU entry records the CPU revision. A changed revision waits for in-flight GPU use,
replaces that entry and reuses the same stable ID; changing project roots clears the previous
project's GPU cache. Vulkan handles remain renderer-private. External linked sources are imported by
the existing AssetBrowser path before runtime use; runtime resources remain inside the project root.
