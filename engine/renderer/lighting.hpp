#pragma once

#include "engine/core/camera.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fps::renderer {

struct Bounds {
    core::Vec3 minimum{};
    core::Vec3 maximum{};
};

// Grows world-space bounds by an axis-aligned box centered at `center`.
void includeBox(std::optional<Bounds> &bounds, core::Vec3 center, core::Vec3 halfExtents);

// The sun is shadowed by cascaded maps (cascades.hpp, ADR 0053); `Bounds` still
// describes the scene extent that sets how far casters outside a cascade may lie.

// Clustered-forward local light (ADR 0050, ADR 0051) in renderer terms: world position, travel
// direction (spot only), linear colour and intensity, attenuation radius, source radius and spot
// cone cosines.
struct LocalLight {
    core::Vec3 position{};
    core::Vec3 direction{0, -1, 0};
    core::Vec3 color{1, 1, 1};
    float intensity = 0;
    float radius = 1;
    float sourceRadius = 0;
    float cosInner = 1;
    float cosOuter = 0;
    bool spot = false;
    // Shadow map request (ADR 0051) and Unreal-style bias controls (0..1, 0.5 neutral).
    bool castShadows = false;
    float shadowBias = 0.5f;
    float shadowSlopeBias = 0.5f;
};

// Upper bound of local lights shaded per frame (the light buffer holds this many).
inline constexpr std::size_t maxVisibleLights = 256;

// Per-frame light selection: drops invalid, black or zero-radius lights and lights whose
// influence sphere lies entirely behind the viewer, then keeps the `limit` most important ones
// (intensity * radius^2 over the squared distance from the viewer to the influence sphere),
// most important first. Ties keep input order so the selection is stable frame to frame.
std::vector<LocalLight> selectLights(std::span<const LocalLight> lights, core::Vec3 viewer,
                                     core::Vec3 viewForward, std::size_t limit = maxVisibleLights);

// CPU mirror of the scene shader's distance falloff: inverse-square (clamped inside the source
// radius, minimum 5 cm) times the smooth window (1 - (d / radius)^4)^2, exactly zero at radius.
float localLightAttenuation(float distance, float radius, float sourceRadius);

// CPU mirror of the shader's spot cone: 1 inside the inner cone, 0 outside the outer cone,
// smoothstep in between. `cosAngle` is the cosine between the spot axis and the surface.
float spotConeFactor(float cosAngle, float cosInner, float cosOuter);

// Column-major point transform used by CPU verification of the shadow projection.
core::Vec3 transformPoint(const core::Mat4 &matrix, core::Vec3 point);

// ---- Local light shadows (ADR 0051) ---------------------------------------------------------

// Shadow-map layers a light needs: a Spot one perspective map, a Point six cube faces.
inline constexpr unsigned pointShadowFaces = 6;
inline unsigned localShadowLayerCount(const LocalLight &light) {
    return light.spot ? 1u : pointShadowFaces;
}
// Near plane of every local shadow projection, metres. Far is the light radius.
inline constexpr float localShadowNear = 0.05f;

// Result of assigning shadow-map layers to the importance-ranked visible lights.
struct ShadowAllocation {
    std::vector<int> baseLayer; // per input light: first layer, or -1 = unshadowed
    unsigned candidates = 0;    // lights that asked for a shadow
    unsigned shadowed = 0;      // lights that got layers
    unsigned layersUsed = 0;
    unsigned fallbacks = 0; // candidates that fell back to unshadowed (budget or layers exhausted)
};

// Greedy, importance-ordered allocation: `ranked` is most important first (selectLights order).
// A light that asks for a shadow gets layers while fewer than `maxLights` lights are shadowed and
// enough of the `layers` remain; one that does not fit falls back to unshadowed and later, cheaper
// lights may still fit.
ShadowAllocation allocateLocalShadows(std::span<const LocalLight> ranked, unsigned maxLights,
                                      unsigned layers);

// Cube face basis shared with scene.frag: face order +X, -X, +Y, -Y, +Z, -Z; `forward` is the
// face axis and `up` its screen-up; screen-right is cross(forward, up).
struct ShadowFaceBasis {
    core::Vec3 forward;
    core::Vec3 up;
    core::Vec3 right;
};
ShadowFaceBasis pointShadowFace(unsigned face);
// Face (0..5) a world-space offset from the light falls on: its dominant axis and sign.
unsigned pointShadowFaceFor(core::Vec3 offset);
// Half-extent of a cube face in tangent units: slightly above 1 so PCF taps at a face border
// stay inside the map (about two guard texels each side).
float pointShadowTanHalf(unsigned resolution);

// Perspective view-projection with depth 0..1, clip.w = distance along `forward`, for a shadow
// map of `eye` looking along `forward` with half-extent `tanHalf` and the given near/far planes.
core::Mat4 perspectiveShadowMatrix(core::Vec3 eye, core::Vec3 forward, core::Vec3 up, float tanHalf,
                                   float nearPlane, float farPlane);
core::Mat4 pointShadowMatrix(const LocalLight &light, unsigned face, unsigned resolution);
core::Mat4 spotShadowMatrix(const LocalLight &light);
// Hardware depth (0..1) a perspective shadow map stores for a surface `distance` metres along
// the map's axis, the value scene.frag compares after applying the light's bias.
float shadowDepthForDistance(float distance, float nearPlane, float farPlane);
// Whether a sphere may overlap the frustum of a shadow view-projection (the six clip planes of
// a matrix built by perspectiveShadowMatrix). Used to skip casters outside a shadow map.
bool sphereInViewProjection(const core::Mat4 &viewProjection, core::Vec3 centre, float radius);

// ---- Clustered forward lighting (ADR 0051) ---------------------------------------------------

inline constexpr unsigned clusterGridX = 16;
inline constexpr unsigned clusterGridY = 9;
inline constexpr unsigned clusterGridZ = 24;
inline constexpr unsigned clusterCount = clusterGridX * clusterGridY * clusterGridZ;
// Lights stored per cluster; further (less important) ones are counted as overflow.
inline constexpr unsigned maxLightsPerCluster = 64;

// Camera basis the cluster grid is built from. Mirrors the renderer's uniform: `forward`,
// `right` and `up` are unit vectors, depth is measured along `forward`.
struct ClusterView {
    core::Vec3 position{};
    core::Vec3 forward{0, 0, -1};
    core::Vec3 right{1, 0, 0};
    core::Vec3 up{0, 1, 0};
    float tanHalfY = 0.5773f; // tan(vertical fov / 2)
    float aspect = 1;         // viewport width / height
    float nearPlane = 0.05f;
    float farPlane = 100;
    // Orthographic view (ADR 0062): tiles span +-orthoHalfWidth/Height metres, not an angle.
    bool orthographic = false;
    float orthoHalfWidth = 10;
    float orthoHalfHeight = 5;
};

struct ClusterGrid {
    // Per cluster (x fastest, then y, then z slice): first index into `indices`, and light count.
    std::vector<std::uint32_t> ranges;
    std::vector<std::uint32_t>
        indices;                   // light indices (into the light array), most important first
    std::uint32_t maxCount = 0;    // largest per-cluster count (after the cap)
    std::uint32_t occupied = 0;    // clusters holding at least one light
    std::uint64_t assignments = 0; // total stored light-cluster pairs
    std::uint64_t overflow = 0;    // pairs dropped by maxLightsPerCluster
    // Scratch: per light, a valid flag and the inclusive cluster box x0 x1 y0 y1 z0 z1.
    std::vector<std::array<std::uint8_t, 7>> boxes;
};

// Exponential depth slice for a view depth (clamped into 0..clusterGridZ-1); shared with
// scene.frag. Depths nearer than the near plane map to slice 0.
unsigned clusterSlice(float depth, float nearPlane, float farPlane);
// First view depth of a slice (the inverse of clusterSlice).
float clusterSliceNear(unsigned slice, float nearPlane, float farPlane);
// Cluster (x fastest) containing a world point, or nullopt when it is outside the view frustum
// laterally or behind the camera. Depth beyond the far plane clamps into the last slice.
std::optional<unsigned> clusterIndexForPoint(const ClusterView &view, core::Vec3 point);
// CPU light assignment: every light is stored in each cluster its influence sphere may touch
// (conservative: a light never misses a cluster it affects). Ranges and indices are rebuilt in
// `grid`, reusing its storage.
void assignLightsToClusters(std::span<const LocalLight> lights, const ClusterView &view,
                            ClusterGrid &grid);

} // namespace fps::renderer
