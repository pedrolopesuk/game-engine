#pragma once

// Viewport navigation helpers for the overlay gizmo and the zoom/pan/orbit buttons (ADR 0061).
// Pure math on the editor camera so the click-to-align and drag behaviour is unit-tested.

#include "engine/core/camera.hpp"

#include <algorithm>
#include <cmath>

namespace fps::editor::nav {

constexpr float pitchLimit = 1.5f;
constexpr float defaultPivotDistance = 10.f;

inline core::Vec3 forward(const core::Camera &camera) {
    return {-std::sin(camera.yaw) * std::cos(camera.pitch), std::sin(camera.pitch),
            -std::cos(camera.yaw) * std::cos(camera.pitch)};
}

inline core::Vec3 right(const core::Camera &camera) {
    return {std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
}

inline core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline core::Vec3 up(const core::Camera &camera) {
    return cross(right(camera), forward(camera));
}

// Where a world axis lands in the gizmo: x right, y up (math orientation), depth > 0 away from the
// viewer.
struct AxisProjection {
    float x = 0;
    float y = 0;
    float depth = 0;
};

inline AxisProjection projectAxis(const core::Camera &camera, core::Vec3 axis) {
    return {dot(axis, right(camera)), dot(axis, up(camera)), dot(axis, forward(camera))};
}

// Axis 0/1/2 = X/Y/Z; `positive` picks which end the view looks from (+X side or -X side).
inline core::Vec3 axisVector(int axis, bool positive) {
    const float sign = positive ? 1.f : -1.f;
    return {axis == 0 ? sign : 0.f, axis == 1 ? sign : 0.f, axis == 2 ? sign : 0.f};
}

inline void lookAlong(core::Camera &camera, core::Vec3 direction) {
    const float horizontal = std::sqrt(direction.x * direction.x + direction.z * direction.z);
    if (horizontal > 1e-4f)
        camera.yaw = std::atan2(-direction.x, -direction.z);
    camera.pitch =
        std::clamp(std::asin(std::clamp(direction.y, -1.f, 1.f)), -pitchLimit, pitchLimit);
}

// Click-to-align: view the scene from the chosen axis end, orbiting about the point the camera
// currently looks at (`pivotDistance` ahead) so the framed content stays put.
inline void alignToAxis(core::Camera &camera, int axis, bool positive,
                        float pivotDistance = defaultPivotDistance) {
    const auto f = forward(camera);
    const core::Vec3 pivot{camera.position.x + f.x * pivotDistance,
                           camera.position.y + f.y * pivotDistance,
                           camera.position.z + f.z * pivotDistance};
    const auto view = axisVector(axis, positive);
    lookAlong(camera, {-view.x, -view.y, -view.z});
    const auto nf = forward(camera);
    camera.position = {pivot.x - nf.x * pivotDistance, pivot.y - nf.y * pivotDistance,
                       pivot.z - nf.z * pivotDistance};
}

// Drag on the gizmo or the orbit control: rotate about the point `pivotDistance` ahead.
inline void orbit(core::Camera &camera, float dx, float dy,
                  float pivotDistance = defaultPivotDistance) {
    const auto f = forward(camera);
    const core::Vec3 pivot{camera.position.x + f.x * pivotDistance,
                           camera.position.y + f.y * pivotDistance,
                           camera.position.z + f.z * pivotDistance};
    camera.yaw = std::remainder(camera.yaw - dx * 0.01f, 6.2831853f);
    camera.pitch = std::clamp(camera.pitch - dy * 0.01f, -pitchLimit, pitchLimit);
    const auto nf = forward(camera);
    camera.position = {pivot.x - nf.x * pivotDistance, pivot.y - nf.y * pivotDistance,
                       pivot.z - nf.z * pivotDistance};
}

// Pan: slide in the view plane. `scale` is meters per pixel.
inline void pan(core::Camera &camera, float dx, float dy, float scale = 0.02f) {
    const auto r = right(camera);
    const auto u = up(camera);
    camera.position.x += (-r.x * dx + u.x * dy) * scale;
    camera.position.y += (-r.y * dx + u.y * dy) * scale;
    camera.position.z += (-r.z * dx + u.z * dy) * scale;
}

// Zoom: dolly along the view direction; dragging up (negative dy) moves forward.
inline void dolly(core::Camera &camera, float dy, float scale = 0.03f) {
    const auto f = forward(camera);
    camera.position.x -= f.x * dy * scale;
    camera.position.y -= f.y * dy * scale;
    camera.position.z -= f.z * dy * scale;
}

// Orthographic-style view: a narrow field of view with the camera pulled back so the framing at
// `pivotDistance` is unchanged. The renderer only has a perspective projection, so this is an
// approximation that flattens perspective.
constexpr float orthoFieldOfView = 0.2f;

inline float orthoDistanceFor(float perspectiveFov, float pivotDistance) {
    return pivotDistance * std::tan(perspectiveFov * .5f) / std::tan(orthoFieldOfView * .5f);
}

inline void enterOrtho(core::Camera &camera, float perspectiveFov,
                       float pivotDistance = defaultPivotDistance) {
    const auto f = forward(camera);
    const float back = orthoDistanceFor(perspectiveFov, pivotDistance) - pivotDistance;
    camera.position = {camera.position.x - f.x * back, camera.position.y - f.y * back,
                       camera.position.z - f.z * back};
}

inline void leaveOrtho(core::Camera &camera, float perspectiveFov,
                       float pivotDistance = defaultPivotDistance) {
    const auto f = forward(camera);
    const float back = orthoDistanceFor(perspectiveFov, pivotDistance) - pivotDistance;
    camera.position = {camera.position.x + f.x * back, camera.position.y + f.y * back,
                       camera.position.z + f.z * back};
}

} // namespace fps::editor::nav
