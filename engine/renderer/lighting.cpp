#include "engine/renderer/lighting.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::renderer {
namespace {

bool finite(core::Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

core::Vec3 subtract(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

core::Vec3 scale(core::Vec3 value, float factor) {
    return {value.x * factor, value.y * factor, value.z * factor};
}

core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

core::Vec3 normalized(core::Vec3 value) {
    const float length = std::sqrt(dot(value, value));
    return scale(value, 1.0f / length);
}

} // namespace

void includeBox(std::optional<Bounds> &bounds, core::Vec3 center, core::Vec3 halfExtents) {
    if (!finite(center) || !finite(halfExtents) || halfExtents.x < 0 || halfExtents.y < 0 ||
        halfExtents.z < 0)
        throw std::invalid_argument(
            "shadow bounds require finite centers and non-negative extents");
    const core::Vec3 low = subtract(center, halfExtents);
    const core::Vec3 high = add(center, halfExtents);
    if (!bounds) {
        bounds = Bounds{low, high};
        return;
    }
    bounds->minimum = {std::min(bounds->minimum.x, low.x), std::min(bounds->minimum.y, low.y),
                       std::min(bounds->minimum.z, low.z)};
    bounds->maximum = {std::max(bounds->maximum.x, high.x), std::max(bounds->maximum.y, high.y),
                       std::max(bounds->maximum.z, high.z)};
}

core::Mat4 lightViewProjection(core::Vec3 direction, const Bounds &bounds,
                               unsigned shadowMapResolution) {
    if (!finite(direction) || std::abs(dot(direction, direction) - 1.0f) > 1e-3f)
        throw std::invalid_argument("sun shadow direction must be a finite unit vector");
    if (shadowMapResolution == 0)
        throw std::invalid_argument("shadow map resolution must be non-zero");
    if (!finite(bounds.minimum) || !finite(bounds.maximum) || bounds.maximum.x < bounds.minimum.x ||
        bounds.maximum.y < bounds.minimum.y || bounds.maximum.z < bounds.minimum.z)
        throw std::invalid_argument("sun shadow bounds must be finite and non-empty");

    const core::Vec3 center{(bounds.minimum.x + bounds.maximum.x) * 0.5f,
                            (bounds.minimum.y + bounds.maximum.y) * 0.5f,
                            (bounds.minimum.z + bounds.maximum.z) * 0.5f};
    const core::Vec3 half{(bounds.maximum.x - bounds.minimum.x) * 0.5f,
                          (bounds.maximum.y - bounds.minimum.y) * 0.5f,
                          (bounds.maximum.z - bounds.minimum.z) * 0.5f};
    // A sphere gives a rotation-independent orthographic footprint for the scene bounds.
    const float radius = std::max(std::sqrt(dot(half, half)), 0.01f);
    const core::Vec3 forward = scale(direction, -1.0f);
    const core::Vec3 worldUp =
        std::abs(forward.y) > 0.99f ? core::Vec3{0, 0, 1} : core::Vec3{0, 1, 0};
    const core::Vec3 right = normalized(cross(forward, worldUp));
    const core::Vec3 up = cross(right, forward);

    const float texelWorldSize = (2.0f * radius) / static_cast<float>(shadowMapResolution);
    const float centerX = dot(right, center);
    const float centerY = dot(up, center);
    const float snappedX = std::round(centerX / texelWorldSize) * texelWorldSize;
    const float snappedY = std::round(centerY / texelWorldSize) * texelWorldSize;
    const core::Vec3 snappedCenter =
        add(center, add(scale(right, snappedX - centerX), scale(up, snappedY - centerY)));

    const float distance = radius * 2.0f;
    const core::Vec3 eye = add(snappedCenter, scale(direction, distance));
    auto view = core::identity();
    view.at(0, 0) = right.x;
    view.at(0, 1) = right.y;
    view.at(0, 2) = right.z;
    view.at(1, 0) = up.x;
    view.at(1, 1) = up.y;
    view.at(1, 2) = up.z;
    view.at(2, 0) = -forward.x;
    view.at(2, 1) = -forward.y;
    view.at(2, 2) = -forward.z;
    view.at(0, 3) = -dot(right, eye);
    view.at(1, 3) = -dot(up, eye);
    view.at(2, 3) = dot(forward, eye);

    const float nearPlane = distance - radius;
    const float farPlane = distance + radius;
    auto projection = core::identity();
    projection.at(0, 0) = 1.0f / radius;
    projection.at(1, 1) = 1.0f / radius;
    projection.at(2, 2) = -1.0f / (farPlane - nearPlane);
    projection.at(2, 3) = -nearPlane / (farPlane - nearPlane);
    return core::multiply(projection, view);
}

core::Vec3 transformPoint(const core::Mat4 &matrix, core::Vec3 point) {
    const float x = matrix.at(0, 0) * point.x + matrix.at(0, 1) * point.y +
                    matrix.at(0, 2) * point.z + matrix.at(0, 3);
    const float y = matrix.at(1, 0) * point.x + matrix.at(1, 1) * point.y +
                    matrix.at(1, 2) * point.z + matrix.at(1, 3);
    const float z = matrix.at(2, 0) * point.x + matrix.at(2, 1) * point.y +
                    matrix.at(2, 2) * point.z + matrix.at(2, 3);
    const float w = matrix.at(3, 0) * point.x + matrix.at(3, 1) * point.y +
                    matrix.at(3, 2) * point.z + matrix.at(3, 3);
    if (!std::isfinite(w) || std::abs(w) < 1e-6f)
        throw std::invalid_argument("shadow matrix transformed a point to invalid w");
    return {x / w, y / w, z / w};
}

} // namespace fps::renderer
