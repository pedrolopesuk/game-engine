#pragma once

#include "engine/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace fps::editor {

struct Point {
    float x = 0;
    float y = 0;
};
struct Viewport {
    float x = 0;
    float y = 0;
    float width = 1;
    float height = 1;
};
struct Ray {
    core::Vec3 origin;
    core::Vec3 direction;
};

struct BoxHit {
    float distance = 0;
    core::Vec3 normal;
};

inline core::Vec3 subtract(core::Vec3 a, core::Vec3 b);
inline core::Vec3 transformDirection(const core::Mat4 &matrix, core::Vec3 v);

inline std::optional<BoxHit> intersectBox(Ray ray, const scene::Transform &transform,
                                          float nearPlane = 0) {
    const auto rotation = core::modelMatrix({}, {1, 1, 1}, transform.rotation);
    const auto local = [&](core::Vec3 value) {
        return core::Vec3{
            rotation.at(0, 0) * value.x + rotation.at(1, 0) * value.y + rotation.at(2, 0) * value.z,
            rotation.at(0, 1) * value.x + rotation.at(1, 1) * value.y + rotation.at(2, 1) * value.z,
            rotation.at(0, 2) * value.x + rotation.at(1, 2) * value.y +
                rotation.at(2, 2) * value.z};
    };
    const auto origin = local(subtract(ray.origin, transform.position));
    const auto direction = local(ray.direction);
    const float origins[]{origin.x, origin.y, origin.z};
    const float directions[]{direction.x, direction.y, direction.z};
    const float scales[]{transform.scale.x, transform.scale.y, transform.scale.z};
    float entry = -std::numeric_limits<float>::infinity();
    float exit = std::numeric_limits<float>::infinity();
    int entryAxis = -1;
    int exitAxis = -1;
    float entrySign = 0;
    float exitSign = 0;
    for (int axis = 0; axis < 3; ++axis) {
        const float minimum = -scales[axis] * .5f;
        const float maximum = scales[axis] * .5f;
        if (std::abs(directions[axis]) < 1e-7f) {
            if (origins[axis] < minimum || origins[axis] > maximum)
                return std::nullopt;
            continue;
        }
        const float nearValue = (minimum - origins[axis]) / directions[axis];
        const float farValue = (maximum - origins[axis]) / directions[axis];
        const float axisEntry = std::min(nearValue, farValue);
        const float axisExit = std::max(nearValue, farValue);
        if (axisEntry > entry) {
            entry = axisEntry;
            entryAxis = axis;
            entrySign = nearValue < farValue ? -1.f : 1.f;
        }
        if (axisExit < exit) {
            exit = axisExit;
            exitAxis = axis;
            exitSign = farValue < nearValue ? -1.f : 1.f;
        }
    }
    if (entry > exit || exit < nearPlane)
        return std::nullopt;
    const bool entering = entry >= nearPlane;
    const float distance = entering ? entry : exit;
    const int axis = entering ? entryAxis : exitAxis;
    const float sign = entering ? entrySign : exitSign;
    if (axis < 0 || distance < nearPlane)
        return std::nullopt;
    core::Vec3 normal{};
    (&normal.x)[axis] = sign;
    return BoxHit{distance, transformDirection(rotation, normal)};
}
enum class TransformTool { Move, Rotate, Scale };

inline core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline core::Vec3 subtract(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline core::Vec3 scale(core::Vec3 a, float s) {
    return {a.x * s, a.y * s, a.z * s};
}
inline float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline core::Vec3 transformDirection(const core::Mat4 &matrix, core::Vec3 v) {
    return {matrix.at(0, 0) * v.x + matrix.at(0, 1) * v.y + matrix.at(0, 2) * v.z,
            matrix.at(1, 0) * v.x + matrix.at(1, 1) * v.y + matrix.at(1, 2) * v.z,
            matrix.at(2, 0) * v.x + matrix.at(2, 1) * v.y + matrix.at(2, 2) * v.z};
}
inline core::Vec3 forward(const core::Camera &camera) {
    return {-std::sin(camera.yaw) * std::cos(camera.pitch), std::sin(camera.pitch),
            -std::cos(camera.yaw) * std::cos(camera.pitch)};
}

// Local space rotates the gizmo axes by the entity's rotation; world space uses the world axes.
inline core::Vec3 gizmoAxis(const scene::Transform &transform, TransformTool tool, int axis,
                            bool local = false) {
    const core::Vec3 axes[]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    if (tool == TransformTool::Move) {
        return local ? transformDirection(core::modelMatrix({}, {1, 1, 1}, transform.rotation),
                                          axes[axis])
                     : axes[axis];
    }
    auto rotation = transform.rotation;
    if (tool == TransformTool::Rotate) {
        // Euler derivative axes: Rz*Ry*X, Rz*Y, world Z.
        rotation.x = 0;
        if (axis >= 1)
            rotation.y = 0;
        if (axis == 2)
            rotation.z = 0;
    } else if (!local) {
        return axes[axis];
    }
    return transformDirection(core::modelMatrix({}, {1, 1, 1}, rotation), axes[axis]);
}

// Snaps a scalar to the nearest multiple of `step` (step <= 0 disables snapping).
inline float snapValue(float value, float step) {
    return step > 0 ? std::round(value / step) * step : value;
}

inline std::array<core::Vec3, 2> ringBasis(core::Vec3 axis) {
    const core::Vec3 reference = std::abs(axis.y) < .9f ? core::Vec3{0, 1, 0} : core::Vec3{1, 0, 0};
    auto u = subtract(reference, scale(axis, dot(reference, axis)));
    u = scale(u, 1 / std::sqrt(dot(u, u)));
    const core::Vec3 v{axis.y * u.z - axis.z * u.y, axis.z * u.x - axis.x * u.z,
                       axis.x * u.y - axis.y * u.x};
    return {u, v};
}

inline std::optional<float> rotationAngle(Ray ray, core::Vec3 origin, core::Vec3 axis) {
    const float denominator = dot(ray.direction, axis);
    if (std::abs(denominator) < .01f)
        return std::nullopt;
    const float distance = dot(subtract(origin, ray.origin), axis) / denominator;
    if (distance <= 0)
        return std::nullopt;
    const auto offset = subtract(add(ray.origin, scale(ray.direction, distance)), origin);
    if (dot(offset, offset) < 1e-6f)
        return std::nullopt;
    const auto basis = ringBasis(axis);
    return std::atan2(dot(offset, basis[1]), dot(offset, basis[0]));
}

inline scene::Transform applyDrag(scene::Transform origin, TransformTool tool, int axis,
                                  core::Vec3 direction, float delta, float length,
                                  bool uniform = false, float snapStep = 0, bool local = false) {
    if (tool == TransformTool::Move) {
        const auto moved = add(origin.position, scale(direction, delta));
        if (snapStep > 0) {
            // Snap only the component(s) the dragged axis touches, so other axes stay intact.
            float *components[]{&origin.position.x, &origin.position.y, &origin.position.z};
            const float before[]{origin.position.x, origin.position.y, origin.position.z};
            const float after[]{moved.x, moved.y, moved.z};
            for (int c = 0; c < 3; ++c) {
                if (std::abs(after[c] - before[c]) > 1e-4f || local) {
                    *components[c] = snapValue(after[c], snapStep);
                }
            }
        } else {
            origin.position = moved;
        }
    } else if (tool == TransformTool::Rotate) {
        const float step = snapStep > 0 ? snapStep : 0;
        const float deltaStep = step > 0 ? step : 0;
        const float angle = *(&origin.rotation.x + axis) + delta;
        const float snapped = deltaStep > 0 ? snapValue(angle, deltaStep) : angle;
        *(&origin.rotation.x + axis) = std::remainder(snapped, 6.2831853f);
    } else {
        const float factor = std::exp(std::clamp(delta / length, -10.f, 10.f));
        float *scales[]{&origin.scale.x, &origin.scale.y, &origin.scale.z};
        for (int component = 0; component < 3; ++component) {
            if (uniform || component == axis) {
                const float scaled = std::clamp(*scales[component] * factor, .01f, 1000.f);
                *scales[component] =
                    snapStep > 0 ? std::max(.01f, snapValue(scaled, snapStep)) : scaled;
            }
        }
    }
    return origin;
}

inline void flyCamera(core::Camera &camera, Point look, core::Vec3 movement, float seconds,
                      bool sprint) {
    camera.yaw = std::remainder(camera.yaw - look.x * .003f, 6.2831853f);
    camera.pitch = std::clamp(camera.pitch - look.y * .003f, -1.5f, 1.5f);
    const core::Vec3 right{std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
    auto direction =
        add(add(scale(right, movement.x), scale(forward(camera), movement.z)), {0, movement.y, 0});
    const float magnitude = std::sqrt(dot(direction, direction));
    if (magnitude > 0)
        camera.position =
            add(camera.position, scale(direction, (sprint ? 12.f : 4.f) * seconds / magnitude));
}

// How far behind the pivot an orthographic editor camera sits, so geometry on both sides of the
// pivot stays inside the near/far range (ADR 0062).
constexpr float orthoViewDistance = 40.f;

// World metres covered by one viewport pixel at view `depth` (perspective) or everywhere
// (orthographic). Gizmo handles use it to keep a constant on-screen size.
inline float worldPerPixel(const core::Camera &camera, Viewport viewport, float depth) {
    if (camera.orthographic)
        return core::orthographicHeight(camera, viewport.width / viewport.height) / viewport.height;
    return 2 * depth * std::tan(camera.verticalFov / 2) / viewport.height;
}

inline void frameCamera(core::Camera &camera, const scene::Transform &transform, float aspect) {
    const float radius = std::sqrt(dot(transform.scale, transform.scale)) * .5f;
    if (camera.orthographic) {
        camera.orthographicWidth = std::max(1.f, 2.4f * radius * std::max(1.f, aspect));
        camera.position = subtract(transform.position, scale(forward(camera), orthoViewDistance));
        return;
    }
    const float tangent = std::tan(camera.verticalFov / 2) * std::min(1.f, aspect);
    const float distance =
        std::max(1.f, radius * std::sqrt(1 + tangent * tangent) / tangent * 1.2f);
    camera.position = subtract(transform.position, scale(forward(camera), distance));
}

inline Ray viewportRay(const core::Camera &camera, Viewport viewport, Point point) {
    const core::Vec3 right{std::cos(camera.yaw), 0, -std::sin(camera.yaw)};
    const auto f = forward(camera);
    const core::Vec3 up{-right.z * f.y, right.z * f.x - right.x * f.z, right.x * f.y};
    if (camera.orthographic) {
        // Parallel rays: the origin slides across the view plane, the direction stays put.
        const float width = camera.orthographicWidth;
        const float height = core::orthographicHeight(camera, viewport.width / viewport.height);
        const float x = (2 * (point.x - viewport.x) / viewport.width - 1) * width * .5f;
        const float y = (1 - 2 * (point.y - viewport.y) / viewport.height) * height * .5f;
        return {add(camera.position, add(scale(right, x), scale(up, y))), f};
    }
    const float tangent = std::tan(camera.verticalFov / 2);
    const float x = (2 * (point.x - viewport.x) / viewport.width - 1) * tangent * viewport.width /
                    viewport.height;
    const float y = (1 - 2 * (point.y - viewport.y) / viewport.height) * tangent;
    const auto direction = add(f, add(scale(right, x), scale(up, y)));
    return {camera.position, scale(direction, 1 / std::sqrt(dot(direction, direction)))};
}

// Nearest visible primitive wins, including world geometry that occludes other actors.
inline std::uint64_t pick(std::span<const scene::Entity> entities, const core::Camera &camera,
                          Viewport viewport, Point point) {
    const auto ray = viewportRay(camera, viewport, point);
    const float depthRate = dot(ray.direction, forward(camera));
    float nearest = camera.farPlane / depthRate;
    std::uint64_t result = 0;
    for (const auto &entity : entities) {
        if (!entity.mesh) {
            continue;
        }
        const auto rotation = core::modelMatrix({}, {1, 1, 1}, entity.transform.rotation);
        const auto local = [&](core::Vec3 v) {
            return core::Vec3{
                rotation.at(0, 0) * v.x + rotation.at(1, 0) * v.y + rotation.at(2, 0) * v.z,
                rotation.at(0, 1) * v.x + rotation.at(1, 1) * v.y + rotation.at(2, 1) * v.z,
                rotation.at(0, 2) * v.x + rotation.at(1, 2) * v.y + rotation.at(2, 2) * v.z};
        };
        const auto origin = local(subtract(ray.origin, entity.transform.position));
        const auto direction = local(ray.direction);
        const auto minimum = scale(entity.transform.scale, -.5f);
        const auto maximum = scale(entity.transform.scale, .5f);
        const float origins[]{origin.x, origin.y, origin.z};
        const float directions[]{direction.x, direction.y, direction.z};
        const float minima[]{minimum.x, minimum.y, minimum.z};
        const float maxima[]{maximum.x, maximum.y, maximum.z};
        float entry = -std::numeric_limits<float>::infinity();
        float exit = std::numeric_limits<float>::infinity();
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(directions[axis]) < 1e-7f) {
                if (origins[axis] < minima[axis] || origins[axis] > maxima[axis]) {
                    exit = -1;
                    break;
                }
                continue;
            }
            const float a = (minima[axis] - origins[axis]) / directions[axis];
            const float b = (maxima[axis] - origins[axis]) / directions[axis];
            entry = std::max(entry, std::min(a, b));
            exit = std::min(exit, std::max(a, b));
        }
        const float nearDistance = camera.nearPlane / depthRate;
        const float hit = entry >= nearDistance ? entry : exit;
        if (entry <= exit && hit >= nearDistance && hit < nearest) {
            nearest = hit;
            result = entity.id;
        }
    }
    return result;
}

inline std::optional<Point> project(const core::Camera &camera, Viewport viewport,
                                    core::Vec3 point) {
    const auto matrix = core::cameraMatrix(camera, viewport.width / viewport.height);
    float clip[4]{};
    for (int row = 0; row < 4; ++row) {
        clip[row] = matrix.at(row, 0) * point.x + matrix.at(row, 1) * point.y +
                    matrix.at(row, 2) * point.z + matrix.at(row, 3);
    }
    if (clip[3] <= 0 || clip[2] < -1e-4f || clip[2] > clip[3] + 1e-4f) {
        return std::nullopt;
    }
    return Point{viewport.x + (clip[0] / clip[3] + 1) * viewport.width / 2,
                 viewport.y + (clip[1] / clip[3] + 1) * viewport.height / 2};
}

// Project the near/far-clipped box, then compute its silhouette (not all twelve box edges).
inline std::vector<Point> outline(const scene::Entity &entity, const core::Camera &camera,
                                  Viewport viewport) {
    core::Vec3 corners[8];
    for (int i = 0; i < 8; ++i) {
        corners[i] =
            add(entity.transform.position,
                transformDirection(
                    core::modelMatrix({}, entity.transform.scale, entity.transform.rotation),
                    {((i & 1) ? .5f : -.5f), ((i & 2) ? .5f : -.5f), ((i & 4) ? .5f : -.5f)}));
    }
    std::vector<Point> points;
    const auto append = [&](core::Vec3 point) {
        if (const auto screen = project(camera, viewport, point)) {
            points.push_back(*screen);
        }
    };
    for (int i = 0; i < 8; ++i) {
        append(corners[i]);
        for (int bit = 1; bit <= 4; bit *= 2) {
            if (i & bit) {
                continue;
            }
            const auto a = corners[i];
            const auto b = corners[i | bit];
            const float da = dot(subtract(a, camera.position), forward(camera));
            const float db = dot(subtract(b, camera.position), forward(camera));
            for (const float plane : {camera.nearPlane, camera.farPlane}) {
                if ((da < plane) != (db < plane)) {
                    append(add(a, scale(subtract(b, a), (plane - da) / (db - da))));
                }
            }
        }
    }
    std::sort(points.begin(), points.end(),
              [](Point a, Point b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    points.erase(std::unique(points.begin(), points.end(),
                             [](Point a, Point b) { return a.x == b.x && a.y == b.y; }),
                 points.end());
    if (points.size() < 3) {
        return {};
    }
    const auto cross = [](Point a, Point b, Point c) {
        return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    };
    std::vector<Point> hull;
    for (const auto point : points) {
        while (hull.size() >= 2 && cross(hull[hull.size() - 2], hull.back(), point) <= 0) {
            hull.pop_back();
        }
        hull.push_back(point);
    }
    const auto lower = hull.size();
    for (auto i = points.rbegin() + 1; i != points.rend(); ++i) {
        while (hull.size() > lower && cross(hull[hull.size() - 2], hull.back(), *i) <= 0) {
            hull.pop_back();
        }
        hull.push_back(*i);
    }
    hull.pop_back();
    return hull;
}

inline float segmentDistance(Point point, Point a, Point b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float lengthSquared = dx * dx + dy * dy;
    const float t =
        lengthSquared > 0
            ? std::clamp(((point.x - a.x) * dx + (point.y - a.y) * dy) / lengthSquared, 0.f, 1.f)
            : 0;
    return std::hypot(point.x - a.x - t * dx, point.y - a.y - t * dy);
}

// Closest point on a world-axis line to the pointer ray. End-on axes cannot be dragged reliably.
inline std::optional<float> axisCoordinate(Ray ray, core::Vec3 origin, core::Vec3 axis) {
    const float b = dot(axis, ray.direction);
    const float denominator = 1 - b * b;
    if (denominator < .001f) {
        return std::nullopt;
    }
    const auto offset = subtract(origin, ray.origin);
    return (b * dot(ray.direction, offset) - dot(axis, offset)) / denominator;
}

// World-space local axis from a transform's rotation.
inline core::Vec3 entityBasis(const scene::Transform &transform, int axis) {
    const core::Vec3 local{axis == 0 ? 1.f : 0.f, axis == 1 ? 1.f : 0.f, axis == 2 ? 1.f : 0.f};
    return transformDirection(core::modelMatrix({}, {1, 1, 1}, transform.rotation), local);
}

// Polyline segments approximating a collider volume for the editor's collision overlay.
inline std::vector<std::pair<core::Vec3, core::Vec3>>
colliderWireframe(const scene::Entity &entity) {
    std::vector<std::pair<core::Vec3, core::Vec3>> segments;
    const auto &t = entity.transform;
    const auto point = [&](core::Vec3 local) {
        return add(t.position, transformDirection(core::modelMatrix({}, t.scale, t.rotation),
                                                  {local.x, local.y, local.z}));
    };
    switch (entity.collider.shape) {
    case scene::ColliderShape::Box: {
        constexpr std::array<std::array<int, 3>, 12> edges{{{{0, 1, 0}},
                                                            {{1, 3, 0}},
                                                            {{3, 2, 0}},
                                                            {{2, 0, 0}},
                                                            {{4, 5, 1}},
                                                            {{5, 7, 1}},
                                                            {{7, 6, 1}},
                                                            {{6, 4, 1}},
                                                            {{0, 4, 2}},
                                                            {{1, 5, 2}},
                                                            {{2, 6, 2}},
                                                            {{3, 7, 2}}}};
        core::Vec3 corners[8];
        for (int i = 0; i < 8; ++i) {
            corners[i] =
                point({((i & 1) ? .5f : -.5f), ((i & 2) ? .5f : -.5f), ((i & 4) ? .5f : -.5f)});
        }
        for (const auto &e : edges) {
            segments.emplace_back(corners[e[0]], corners[e[1]]);
        }
        break;
    }
    case scene::ColliderShape::Sphere: {
        const float r = .5f;
        const auto circle = [&](int a, int b) {
            core::Vec3 previous{};
            for (int step = 0; step <= 32; ++step) {
                const float angle = static_cast<float>(step) / 32 * 6.2831853f;
                core::Vec3 local{};
                float *coordinates[]{&local.x, &local.y, &local.z};
                *coordinates[a] = std::cos(angle) * r;
                *coordinates[b] = std::sin(angle) * r;
                const auto world = point(local);
                if (step > 0) {
                    segments.emplace_back(previous, world);
                }
                previous = world;
            }
        };
        circle(0, 1);
        circle(1, 2);
        circle(0, 2);
        break;
    }
    case scene::ColliderShape::Capsule: {
        const float radius = std::min(t.scale.x, t.scale.z) * .5f;
        const float half = std::max(0.f, t.scale.y * .5f - radius);
        constexpr int steps = 12;
        for (int i = 0; i < steps; ++i) {
            const float angle = static_cast<float>(i) / steps * 6.2831853f;
            const core::Vec3 offset{std::cos(angle) * radius, 0, std::sin(angle) * radius};
            segments.emplace_back(point({offset.x, -half, offset.z}),
                                  point({offset.x, half, offset.z}));
        }
        break;
    }
    case scene::ColliderShape::None:
        break;
    }
    return segments;
}

} // namespace fps::editor
