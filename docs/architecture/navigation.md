# Navigation architecture (M4.6)

## Boundaries and dependency

`fps_navigation` exposes engine-owned bake settings, query status/path points, path-follow state and
debug triangles. Recast and Detour headers/types stay inside `navigation-system.cpp`. CMake builds
only the pinned static Recast and Detour targets; it excludes upstream demo, tests, crowd, tile-cache
and debug utility targets. See ADR 0016 and `LICENSES.md` for the dependency admission.

## Authored input and resource lifecycle

The editor resolves a Scene's world transforms and GameObjectBlueprint colliders before baking. M4.6
accepts static, collision-enabled box colliders. Dynamic/non-colliding/no-shape bodies
do not contribute; an enabled static sphere or capsule fails with the entity name rather than silently
disappearing from navigation. Recast rasterizes the transformed box triangles.

Bake settings are bounded and currently fixed at a 1.8 m agent height, 0.3 m radius, 0.4 m climb,
45-degree maximum slope, 0.2 m horizontal cell size and 0.1 m vertical cell size. The single-tile bake
performs Recast walkable classification, rasterization, span filtering, compact field/erosion, region,
contour, polygon and detail construction, then emits one Detour tile.

`.fpsnav` is an engine-owned little-endian binary resource (format version 1, Recast/Detour generator
version 1.6.0) containing the Detour tile, bake metadata, a deterministic signature of the supported
static collider transforms/settings, and a bounded world-space polygon triangle soup for visualization.
The 32 MiB file bound includes all payloads. Save writes a temporary and backup file and restores the
prior asset if replacement fails. ResourceManager exposes stable `nav://` identity, snapshots,
revision/reload, path confinement and actionable load errors. A changed scene/settings signature is a
separate editor Stale state; the resource remains loadable so users can inspect/rebake it.

## Runtime query and following

`NavigationSystem` copies tile bytes into Detour-owned aligned memory and owns one navmesh/query via
PImpl. Queries project start/goal to the nearest surface within bounded extents, return explicit
InvalidStart, InvalidGoal, Unreachable or Failed status, and produce straight-path corners for
successful routes. Route/corridor storage is capped at 256 entries. `followPath` advances retained
waypoint state by a validated speed and delta; it does not bypass the caller's physics/collision
movement system or claim crowd avoidance.

## Editor and sandbox use

The Viewport toolbar's **Bake Nav** action rebuilds `navigation/<scene-relative-path>.fpsnav` from the
current in-memory resolved scene (for example `navigation/scenes/starter_arena.fpsnav`); it does not
save or modify the `.fps` authored scene. **Nav** draws the
resource's polygon triangles; **Route** queries and draws a cross-cover route in the starter arena.
When collider geometry or settings no longer match the baked signature, the Content Drawer marks the
`.fpsnav` asset Stale and directs the user to rebake. Validate/Reload use the same ResourceManager and
runtime loader.

The sandbox loads the optional `navigation/scenes/starter_arena.fpsnav` if present and displays
translucent navigation triangles through its screen-space debug overlay. The overlay is not
depth-occluded by scene geometry. No nav resource is required for existing starter-project launches;
baking and rebuilding it remain explicit editor actions.

## Scope and limits

One static, single-tile mesh and one baked agent configuration only. No automatic dynamic rebuild,
non-box static collider rasterization, multiple agent radii/areas, off-mesh links, tile streaming,
crowd avoidance, nav modifiers, world-partition support or general AI framework is included.
`gameplay::Bot` consumes the path/query/follow API for M4.7; its behavior and physics policy stay
outside `fps_navigation`. See `docs/architecture/bots.md`.
