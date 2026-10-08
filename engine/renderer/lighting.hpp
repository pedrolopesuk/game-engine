#pragma once

#include "engine/core/camera.hpp"

#include <optional>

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

// Column-major point transform used by CPU verification of the shadow projection.
core::Vec3 transformPoint(const core::Mat4 &matrix, core::Vec3 point);

} // namespace fps::renderer
