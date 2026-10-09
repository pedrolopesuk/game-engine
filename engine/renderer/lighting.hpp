#pragma once

#include "engine/core/camera.hpp"

#include <cstddef>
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

// Stable orthographic sun matrix enclosing the input bounds. Its XY center is snapped to shadow
// texels so sub-texel camera/object motion cannot crawl the shadow projection.
core::Mat4 lightViewProjection(core::Vec3 direction, const Bounds &bounds,
                               unsigned shadowMapResolution);

// Forward-lit local light (ADR 0050) in renderer terms: world position, travel direction (spot
// only), linear colour and intensity, attenuation radius, source radius and spot cone cosines.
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
};

// Upper bound of local lights shaded per frame (the frame uniform holds this many).
inline constexpr std::size_t maxVisibleLights = 64;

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

} // namespace fps::renderer
