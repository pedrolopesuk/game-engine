#pragma once

// Viewport navigation helpers for the overlay gizmo and the zoom/pan/orbit buttons (ADR 0062).
// Pure math on the editor camera so click-to-align, drag and the perspective/orthographic switch
// are unit-tested. Orthographic is a real projection (core::Camera::orthographic): the camera
// sits `orthoViewDistance` behind its pivot and zoom changes `orthographicWidth`.

#include "engine/core/camera.hpp"

#include <algorithm>
#include <cmath>

namespace fps::editor::nav {

constexpr float pitchLimit = 1.5f;
constexpr float halfPi = 1.5707963f;
constexpr float defaultPivotDistance = 10.f;
// Mirrors viewport-tools.hpp's orthoViewDistance; kept here so the helpers stay self-contained.
constexpr float orthoPivotDistance = 40.f;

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

// The point the view orbits and aligns about, and its distance from the camera. A perspective
// camera pivots where its view ray meets the ground plane (what the user is looking at) when that
// is a sensible distance away, else `defaultPivotDistance` ahead; an orthographic camera sits a
// fixed `orthoPivotDistance` behind its pivot.
struct Pivot {
    core::Vec3 point;
    float distance = defaultPivotDistance;
};

inline Pivot pivotOf(const core::Camera &camera) {
    const auto f = forward(camera);
    float distance = camera.orthographic ? orthoPivotDistance : defaultPivotDistance;
    if (!camera.orthographic && f.y < -0.05f && camera.position.y > 0.f)
        distance = std::clamp(-camera.position.y / f.y, 3.f, 80.f);
    return {{camera.position.x + f.x * distance, camera.position.y + f.y * distance,
             camera.position.z + f.z * distance},
            distance};
}

inline void placeAroundPivot(core::Camera &camera, const Pivot &pivot) {
    const auto f = forward(camera);
    camera.position = {pivot.point.x - f.x * pivot.distance, pivot.point.y - f.y * pivot.distance,
                       pivot.point.z - f.z * pivot.distance};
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

// Screen-space hit test of the gizmo ends: the nearest end (smallest depth) whose disc contains the
// pointer. `positions` are the screen centres, `radii` the per-end hit radii; returns -1 for none.
struct GizmoEndHit {
    float x = 0;
    float y = 0;
    float depth = 0;
    float radius = 0;
};

inline int hitTestGizmo(const GizmoEndHit *ends, int count, float pointerX, float pointerY) {
    int best = -1;
    for (int i = 0; i < count; ++i) {
        const float dx = pointerX - ends[i].x;
        const float dy = pointerY - ends[i].y;
        if (dx * dx + dy * dy > ends[i].radius * ends[i].radius)
            continue;
        if (best < 0 || ends[i].depth < ends[best].depth)
            best = i;
    }
    return best;
}

// Looks along `direction`. Unlike free-look this may reach straight up/down (pitch +-90 degrees)
// so Top/Bottom views are exact; for a vertical direction the yaw snaps to the nearest 90 degrees.
inline void lookAlong(core::Camera &camera, core::Vec3 direction) {
    const float horizontal = std::sqrt(direction.x * direction.x + direction.z * direction.z);
    if (horizontal > 1e-4f)
        camera.yaw = std::atan2(-direction.x, -direction.z);
    else // Top / Bottom: a fixed screen-up axis (-Z up on screen for Top) so views are canonical.
        camera.yaw = 0;
    camera.pitch = std::clamp(std::asin(std::clamp(direction.y, -1.f, 1.f)), -halfPi, halfPi);
}

// Click-to-align: view the scene from the chosen axis end, orbiting about the pivot so the framed
// content stays put.
inline void alignToAxis(core::Camera &camera, int axis, bool positive) {
    const auto pivot = pivotOf(camera);
    const auto view = axisVector(axis, positive);
    lookAlong(camera, {-view.x, -view.y, -view.z});
    placeAroundPivot(camera, pivot);
}

// True when the camera looks exactly from the given axis end.
inline bool isAlignedTo(const core::Camera &camera, int axis, bool positive) {
    const auto f = forward(camera);
    const auto view = axisVector(axis, positive);
    return dot(f, {-view.x, -view.y, -view.z}) > 0.9995f;
}

// Which axis end the camera looks from, or false when it is a free view.
inline bool alignedAxis(const core::Camera &camera, int &axis, bool &positive) {
    for (int a = 0; a < 3; ++a)
        for (const bool p : {true, false})
            if (isAlignedTo(camera, a, p)) {
                axis = a;
                positive = p;
                return true;
            }
    return false;
}

// Standard view names: from +Y Top, -Y Bottom, +Z Front, -Z Back, +X Right, -X Left.
inline const char *viewName(const core::Camera &camera) {
    int axis = 0;
    bool positive = true;
    if (!alignedAxis(camera, axis, positive))
        return "User";
    static constexpr const char *names[3][2]{
        {"Left", "Right"}, {"Bottom", "Top"}, {"Back", "Front"}};
    return names[axis][positive ? 1 : 0];
}

// Drag on the gizmo or the orbit control: rotate about the pivot. A drag passes the pivot it
// captured when it started so the point stays fixed even when the view ray leaves the ground.
inline void orbit(core::Camera &camera, float dx, float dy, const Pivot &pivot) {
    camera.yaw = std::remainder(camera.yaw - dx * 0.01f, 6.2831853f);
    camera.pitch = std::clamp(camera.pitch - dy * 0.01f, -pitchLimit, pitchLimit);
    placeAroundPivot(camera, pivot);
}

inline void orbit(core::Camera &camera, float dx, float dy) {
    orbit(camera, dx, dy, pivotOf(camera));
}

// Orbit about an arbitrary world point (the selection, or the view pivot): the camera keeps its
// offset from `focus` in camera space, so the focus stays at the same place on screen while the
// view turns. Used for continuous gizmo drags.
inline void orbitAbout(core::Camera &camera, float dx, float dy, core::Vec3 focus) {
    const auto r = right(camera);
    const auto u = up(camera);
    const auto f = forward(camera);
    const core::Vec3 offset{camera.position.x - focus.x, camera.position.y - focus.y,
                            camera.position.z - focus.z};
    const float a = dot(offset, r);
    const float b = dot(offset, u);
    const float c = dot(offset, f);
    camera.yaw = std::remainder(camera.yaw - dx * 0.01f, 6.2831853f);
    camera.pitch = std::clamp(camera.pitch - dy * 0.01f, -pitchLimit, pitchLimit);
    const auto r2 = right(camera);
    const auto u2 = up(camera);
    const auto f2 = forward(camera);
    camera.position = {focus.x + r2.x * a + u2.x * b + f2.x * c,
                       focus.y + r2.y * a + u2.y * b + f2.y * c,
                       focus.z + r2.z * a + u2.z * b + f2.z * c};
}

// Pan: slide in the view plane. `scale` is metres per pixel; orthographic cameras pass the
// viewport width so one pixel moves the content by exactly one pixel.
inline void pan(core::Camera &camera, float dx, float dy, float scale = 0.02f,
                float viewportWidth = 0) {
    if (camera.orthographic && viewportWidth > 0)
        scale = camera.orthographicWidth / viewportWidth;
    const auto r = right(camera);
    const auto u = up(camera);
    camera.position.x += (-r.x * dx + u.x * dy) * scale;
    camera.position.y += (-r.y * dx + u.y * dy) * scale;
    camera.position.z += (-r.z * dx + u.z * dy) * scale;
}

// Zoom: dolly along the view direction; dragging up (negative dy) moves forward. An orthographic
// camera scales its view size instead (dragging up shrinks it, magnifying the content).
inline void dolly(core::Camera &camera, float dy, float scale = 0.03f) {
    if (camera.orthographic) {
        camera.orthographicWidth =
            std::clamp(camera.orthographicWidth * std::exp(dy * 0.01f), 0.5f, 4000.f);
        return;
    }
    const auto f = forward(camera);
    camera.position.x -= f.x * dy * scale;
    camera.position.y -= f.y * dy * scale;
    camera.position.z -= f.z * dy * scale;
}

// View width that frames the same content at the pivot as the perspective camera did.
inline float orthoWidthFor(float perspectiveFov, float aspect, float pivotDistance) {
    return 2.f * std::tan(perspectiveFov * .5f) * aspect * pivotDistance;
}

// Perspective -> orthographic: same pivot and direction, same framing at the pivot.
inline void enterOrthographic(core::Camera &camera, float aspect) {
    if (camera.orthographic)
        return;
    auto pivot = pivotOf(camera);
    camera.orthographicWidth =
        std::clamp(orthoWidthFor(camera.verticalFov, aspect, pivot.distance), 0.5f, 4000.f);
    camera.orthographic = true;
    pivot.distance = orthoPivotDistance;
    placeAroundPivot(camera, pivot);
}

// Orthographic -> perspective: the dolly distance that keeps the current framing.
inline void leaveOrthographic(core::Camera &camera, float aspect) {
    if (!camera.orthographic)
        return;
    auto pivot = pivotOf(camera);
    const float tangent = std::max(std::tan(camera.verticalFov * .5f) * aspect, 1e-3f);
    pivot.distance = std::clamp(camera.orthographicWidth / (2.f * tangent), 1.f, 200.f);
    camera.orthographic = false;
    placeAroundPivot(camera, pivot);
}

// Looks from the axis end; with `autoOrtho` an axis view also switches to orthographic (as in
// professional DCC tools).
inline void alignView(core::Camera &camera, int axis, bool positive, bool autoOrtho, float aspect) {
    if (autoOrtho && !camera.orthographic)
        enterOrthographic(camera, aspect);
    alignToAxis(camera, axis, positive);
}

// The persistent point and distance the gizmo snaps and orbits about. It follows the selection
// centre (or the view pivot when nothing is selected) but does NOT drift between gizmo
// operations: it is only re-derived when the camera was moved by something else since the last
// gizmo operation (`at` is the camera as the gizmo left it).
struct GizmoPivot {
    bool valid = false;
    core::Vec3 point;
    float distance = defaultPivotDistance;
    core::Camera at;
};

inline bool sameView(const core::Camera &a, const core::Camera &b) {
    const auto close = [](float x, float y) { return std::abs(x - y) < 1e-4f; };
    return a.orthographic == b.orthographic && close(a.position.x, b.position.x) &&
           close(a.position.y, b.position.y) && close(a.position.z, b.position.z) &&
           close(a.yaw, b.yaw) && close(a.pitch, b.pitch) &&
           close(a.orthographicWidth, b.orthographicWidth);
}

// Re-derives the pivot when needed: the selection centre if any (distance = current distance to
// it), else the view pivot (ground point being looked at, or a fixed distance ahead).
inline void ensureGizmoPivot(GizmoPivot &pivot, const core::Camera &camera,
                             const core::Vec3 *selection) {
    if (pivot.valid && sameView(pivot.at, camera))
        return;
    if (selection) {
        const core::Vec3 d{camera.position.x - selection->x, camera.position.y - selection->y,
                           camera.position.z - selection->z};
        pivot.point = *selection;
        pivot.distance = std::clamp(std::sqrt(dot(d, d)), 3.f, 80.f);
    } else {
        const auto view = pivotOf(camera);
        pivot.point = view.point;
        pivot.distance = view.distance;
    }
    pivot.valid = true;
    pivot.at = camera;
}

// Call after the gizmo moved the camera so the pivot is kept for the next operation.
inline void rememberGizmoView(GizmoPivot &pivot, const core::Camera &camera) {
    pivot.at = camera;
}

// The absolute orientation of the view from a gizmo end: +X looks along -X (Right), -X Left, +Y
// looks down (Top), -Y up (Bottom), +Z looks along -Z (Front), -Z Back. Independent of where the
// camera currently looks.
inline void canonicalView(int axis, bool positive, float &yaw, float &pitch) {
    core::Camera target;
    const auto view = axisVector(axis, positive);
    lookAlong(target, {-view.x, -view.y, -view.z});
    yaw = target.yaw;
    pitch = target.pitch;
}

// A short animated snap to an absolute axis view about a fixed pivot: the camera ends exactly at
// `pivot - forward * distance` with the canonical orientation.
struct SnapAnimation {
    bool active = false;
    float elapsed = 0;
    float duration = 0.22f;
    float fromYaw = 0, toYaw = 0;
    float fromPitch = 0, toPitch = 0;
    core::Vec3 focus;
    float fromRight = 0, fromUp = 0, fromForward = 0;
    float toForward = -defaultPivotDistance;
    float targetYaw = 0, targetPitch = 0;
};

inline void startSnap(core::Camera &camera, SnapAnimation &animation, int axis, bool positive,
                      const GizmoPivot &pivot) {
    float yaw = 0, pitch = 0;
    canonicalView(axis, positive, yaw, pitch);
    const core::Vec3 offset{camera.position.x - pivot.point.x, camera.position.y - pivot.point.y,
                            camera.position.z - pivot.point.z};
    animation.active = true;
    animation.elapsed = 0;
    animation.fromYaw = camera.yaw;
    animation.toYaw = camera.yaw + std::remainder(yaw - camera.yaw, 6.2831853f);
    animation.fromPitch = camera.pitch;
    animation.toPitch = pitch;
    animation.focus = pivot.point;
    animation.fromRight = dot(offset, right(camera));
    animation.fromUp = dot(offset, up(camera));
    animation.fromForward = dot(offset, forward(camera));
    animation.toForward = -pivot.distance;
    animation.targetYaw = yaw;
    animation.targetPitch = pitch;
}

// Advances the animation; returns true while it is still running. Smoothstep easing; the final
// step lands exactly on the canonical orientation and the pivot distance.
inline bool stepSnap(core::Camera &camera, SnapAnimation &animation, float seconds) {
    if (!animation.active)
        return false;
    animation.elapsed += seconds;
    const float t = std::clamp(animation.elapsed / animation.duration, 0.f, 1.f);
    const float eased = t * t * (3.f - 2.f * t);
    if (t >= 1.f) {
        camera.yaw = animation.targetYaw;
        camera.pitch = animation.targetPitch;
    } else {
        camera.yaw = animation.fromYaw + (animation.toYaw - animation.fromYaw) * eased;
        camera.pitch = animation.fromPitch + (animation.toPitch - animation.fromPitch) * eased;
    }
    const float a = animation.fromRight * (1.f - eased);
    const float b = animation.fromUp * (1.f - eased);
    const float c = animation.fromForward + (animation.toForward - animation.fromForward) * eased;
    const auto r = right(camera);
    const auto u = up(camera);
    const auto f = forward(camera);
    camera.position = {animation.focus.x + r.x * a + u.x * b + f.x * c,
                       animation.focus.y + r.y * a + u.y * b + f.y * c,
                       animation.focus.z + r.z * a + u.z * b + f.z * c};
    if (t >= 1.f)
        animation.active = false;
    return animation.active;
}

// Gizmo click: an absolute view; clicking the end the view already looks from (the dot facing the
// viewer) goes to the opposite view. With `autoOrtho` the projection switches to orthographic
// first (the pivot is then re-derived, since the camera moved).
inline void beginSnap(core::Camera &camera, SnapAnimation &animation, GizmoPivot &pivot, int axis,
                      bool positive, bool autoOrtho, float aspect, const core::Vec3 *selection) {
    ensureGizmoPivot(pivot, camera, selection);
    if (isAlignedTo(camera, axis, positive))
        positive = !positive;
    if (autoOrtho && !camera.orthographic) {
        const auto keep = pivot.point;
        enterOrthographic(camera, aspect);
        pivot.point = keep;
        pivot.distance = orthoPivotDistance;
    }
    startSnap(camera, animation, axis, positive, pivot);
}

// Gizmo click: look from the axis end; clicking the end the view already looks from flips to the
// opposite end.
inline void snapToAxis(core::Camera &camera, int axis, bool positive, bool autoOrtho,
                       float aspect) {
    if (isAlignedTo(camera, axis, positive))
        positive = !positive;
    alignView(camera, axis, positive, autoOrtho, aspect);
}

} // namespace fps::editor::nav
