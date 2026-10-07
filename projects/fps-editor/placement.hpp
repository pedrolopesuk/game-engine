#pragma once

// Editor-only placement geometry (ADR 0041): bounds, swept-AABB collision with slide, drop to
// surface and cursor surface placement. Pure functions over engine scene types so they can be
// unit tested without the editor UI. Nothing here is used by Play, physics or the sandbox.

#include "engine/scene/scene.hpp"
#include "projects/fps-editor/viewport-tools.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace fps::editor {

struct Aabb {
    core::Vec3 min;
    core::Vec3 max;
};

inline core::Vec3 center(const Aabb &box) {
    return scale(add(box.min, box.max), .5f);
}
inline core::Vec3 halfExtents(const Aabb &box) {
    return scale(subtract(box.max, box.min), .5f);
}
inline Aabb translated(const Aabb &box, core::Vec3 delta) {
    return {add(box.min, delta), add(box.max, delta)};
}
inline Aabb merged(const Aabb &a, const Aabb &b) {
    return {{std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)},
            {std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)}};
}
// Strict overlap: boxes that only touch on a face do not overlap.
inline bool overlaps(const Aabb &a, const Aabb &b) {
    return a.min.x < b.max.x && a.max.x > b.min.x && a.min.y < b.max.y && a.max.y > b.min.y &&
           a.min.z < b.max.z && a.max.z > b.min.z;
}

// World-space placement bounds of a world-transform entity. A sphere collider uses the exact
// bounds of its (possibly scaled) ellipsoid; every other shape, and entities without a collider,
// use the AABB that encloses the oriented unit box the mesh/picking already assume (ADR 0040).
// Rotated boxes are therefore enclosed conservatively (OBB -> AABB).
inline Aabb placementBounds(const scene::Entity &entity) {
    const auto &t = entity.transform;
    const auto rotation = core::modelMatrix({}, {1, 1, 1}, t.rotation);
    const float half[]{t.scale.x * .5f, t.scale.y * .5f, t.scale.z * .5f};
    const bool sphere = entity.collider.shape == scene::ColliderShape::Sphere;
    float extent[3]{};
    for (int row = 0; row < 3; ++row) {
        float sum = 0;
        for (int column = 0; column < 3; ++column) {
            const float term = rotation.at(row, column) * half[column];
            sum += sphere ? term * term : std::abs(term);
        }
        extent[row] = sphere ? std::sqrt(sum) : sum;
    }
    const core::Vec3 e{extent[0], extent[1], extent[2]};
    return {subtract(t.position, e), add(t.position, e)};
}

// Contact tolerance (0.1 mm): faces this close count as touching, never as penetrating, so an
// object stopped flush against a Solid one (with float error either way) can still slide along it
// or move away.
inline constexpr float contactSlop = 1e-4f;

// Overlap deeper than the contact slop on every axis.
inline bool penetrating(const Aabb &a, const Aabb &b) {
    return a.min.x < b.max.x - contactSlop && a.max.x > b.min.x + contactSlop &&
           a.min.y < b.max.y - contactSlop && a.max.y > b.min.y + contactSlop &&
           a.min.z < b.max.z - contactSlop && a.max.z > b.min.z + contactSlop;
}

struct SweepHit {
    float time = 1;    // Fraction of the move delta at first contact (0..1).
    core::Vec3 normal; // Obstacle face normal, pointing toward the moving box.
};

// Continuous AABB sweep of `moving` along `delta` against a static `obstacle`. Boxes that already
// overlap are not reported (see constrainOverlapping). Touching faces report time 0 when moving
// into them and nothing when sliding along them.
inline std::optional<SweepHit> sweepAabb(const Aabb &moving, core::Vec3 delta,
                                         const Aabb &obstacle) {
    if (penetrating(moving, obstacle))
        return std::nullopt;
    const float movingMin[]{moving.min.x, moving.min.y, moving.min.z};
    const float movingMax[]{moving.max.x, moving.max.y, moving.max.z};
    const float obstacleMin[]{obstacle.min.x, obstacle.min.y, obstacle.min.z};
    const float obstacleMax[]{obstacle.max.x, obstacle.max.y, obstacle.max.z};
    const float d[]{delta.x, delta.y, delta.z};
    float entry = -std::numeric_limits<float>::infinity();
    float exit = std::numeric_limits<float>::infinity();
    int entryAxis = -1;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(d[axis]) < 1e-9f) {
            // Not moving on this axis: only a real (beyond-slop) overlap can block. Faces that
            // merely touch, like a plane resting on a leg top, let the box slide.
            if (!(movingMin[axis] < obstacleMax[axis] - contactSlop &&
                  movingMax[axis] > obstacleMin[axis] + contactSlop))
                return std::nullopt;
            continue;
        }
        // Gaps within the slop (touching, or float error after a previous stop) count as zero.
        const float gap =
            d[axis] > 0 ? obstacleMin[axis] - movingMax[axis] : movingMin[axis] - obstacleMax[axis];
        const float axisEntry =
            (gap >= -contactSlop ? std::max(gap, 0.f) : gap) / std::abs(d[axis]);
        const float leave = d[axis] > 0 ? (obstacleMax[axis] - movingMin[axis]) / d[axis]
                                        : (obstacleMin[axis] - movingMax[axis]) / d[axis];
        if (axisEntry > entry) {
            entry = axisEntry;
            entryAxis = axis;
        }
        exit = std::min(exit, leave);
    }
    if (entryAxis < 0 || entry >= exit || entry < 0 || entry > 1)
        return std::nullopt;
    SweepHit hit{entry, {}};
    (&hit.normal.x)[entryAxis] = d[entryAxis] > 0 ? -1.f : 1.f;
    return hit;
}

// Overlap depth: the least per-axis overlap, i.e. the distance needed to separate (0 when apart).
inline float penetrationDepth(const Aabb &a, const Aabb &b) {
    const float depth = std::min({std::min(a.max.x, b.max.x) - std::max(a.min.x, b.min.x),
                                  std::min(a.max.y, b.max.y) - std::max(a.min.y, b.min.y),
                                  std::min(a.max.z, b.max.z) - std::max(a.min.z, b.min.z)});
    return std::max(depth, 0.f);
}

// For an obstacle the moving box already penetrates: the box is never pushed out, and any delta
// component that would make the overlap deeper is removed. Components that keep or reduce the
// depth stay, so the box can always back out, slide, or (for a thin box such as a plane inside a
// leg) travel along its thin axis until it is clear. Only the end point is checked.
inline core::Vec3 constrainOverlapping(const Aabb &moving, core::Vec3 delta, const Aabb &obstacle) {
    if (!penetrating(moving, obstacle))
        return delta;
    const float depth = penetrationDepth(moving, obstacle);
    const auto deeper = [&](core::Vec3 move) {
        return penetrationDepth(translated(moving, move), obstacle) > depth + contactSlop;
    };
    for (int axis = 0; axis < 3; ++axis) {
        core::Vec3 single{};
        (&single.x)[axis] = (&delta.x)[axis];
        if (deeper(single))
            (&delta.x)[axis] = 0;
    }
    return deeper(delta) ? core::Vec3{} : delta;
}

// Clamps a translation so `moving` stops at the first Solid obstacle and slides along it with the
// remaining motion (up to three contacts, one per axis). Returns the allowed delta.
inline core::Vec3 clampMove(const Aabb &moving, core::Vec3 delta, std::span<const Aabb> obstacles) {
    core::Vec3 allowed{};
    auto box = moving;
    auto remaining = delta;
    for (int iteration = 0; iteration < 4; ++iteration) {
        for (const auto &obstacle : obstacles)
            remaining = constrainOverlapping(box, remaining, obstacle);
        if (dot(remaining, remaining) < 1e-14f)
            break;
        std::optional<SweepHit> first;
        for (const auto &obstacle : obstacles)
            if (const auto hit = sweepAabb(box, remaining, obstacle))
                if (!first || hit->time < first->time)
                    first = hit;
        if (!first) {
            allowed = add(allowed, remaining);
            break;
        }
        const auto step = scale(remaining, first->time);
        allowed = add(allowed, step);
        box = translated(box, step);
        // Slide: drop the blocked component of the rest of the motion.
        auto rest = scale(remaining, 1 - first->time);
        rest = subtract(rest, scale(first->normal, dot(rest, first->normal)));
        remaining = rest;
    }
    return allowed;
}

// Multi-selection (ADR 0042): one translation shared by several boxes. Each box clamps the
// candidate in turn, so the most restrictive stop (and slide) wins; passes repeat until every box
// accepts the same delta unchanged. If they never agree (opposing slides), nothing moves.
inline core::Vec3 clampGroupMove(std::span<const Aabb> moving, core::Vec3 delta,
                                 std::span<const Aabb> obstacles) {
    auto allowed = delta;
    for (int pass = 0; pass < 6; ++pass) {
        bool stable = true;
        for (const auto &box : moving) {
            const auto clamped = clampMove(box, allowed, obstacles);
            const auto change = subtract(clamped, allowed);
            if (dot(change, change) > 1e-12f) {
                allowed = clamped;
                stable = false;
            }
        }
        if (stable)
            return allowed;
    }
    return {};
}

// Gizmo/nudge collision applies to translation only, and Alt bypasses it for the current drag.
inline bool placementCollisionActive(TransformTool tool, bool altHeld, bool anySolid) {
    return tool == TransformTool::Move && !altHeld && anySolid;
}

// Distance the selection must move down (-Y) to rest on the highest surface top below it whose
// XZ footprint overlaps the selection's. Surfaces the selection already penetrates are ignored.
// Returns nullopt when nothing is below.
inline std::optional<float> dropDistance(const Aabb &moving, std::span<const Aabb> surfaces) {
    constexpr float tolerance = 1e-4f;
    std::optional<float> best;
    for (const auto &surface : surfaces) {
        const bool footprint = moving.min.x < surface.max.x && moving.max.x > surface.min.x &&
                               moving.min.z < surface.max.z && moving.max.z > surface.min.z;
        if (!footprint || surface.max.y > moving.min.y + tolerance)
            continue;
        const float distance = std::max(0.f, moving.min.y - surface.max.y);
        if (!best || distance < *best)
            best = distance;
    }
    return best;
}

struct SurfaceRayHit {
    float distance = 0;
    core::Vec3 point;
    core::Vec3 normal;
    std::uint64_t entity = 0;
};

// Nearest visible-mesh oriented box hit along `ray`, skipping `excluded` ids (the selection).
inline std::optional<SurfaceRayHit> raycastSurfaces(Ray ray,
                                                    std::span<const scene::Entity> entities,
                                                    std::span<const std::uint64_t> excluded,
                                                    float nearPlane = 0) {
    std::optional<SurfaceRayHit> best;
    for (const auto &entity : entities) {
        if (!entity.mesh ||
            std::find(excluded.begin(), excluded.end(), entity.id) != excluded.end())
            continue;
        if (const auto hit = intersectBox(ray, entity.transform, nearPlane))
            if (!best || hit->distance < best->distance)
                best = SurfaceRayHit{hit->distance,
                                     add(ray.origin, scale(ray.direction, hit->distance)),
                                     hit->normal, entity.id};
    }
    return best;
}

// True when a unit normal lies along a world axis (bounds picking on unrotated boxes).
inline bool axisAligned(core::Vec3 normal) {
    return std::max({std::abs(normal.x), std::abs(normal.y), std::abs(normal.z)}) > .999f;
}

// Euler rotation (X then Y then Z, no yaw) whose local +Y points along the unit `normal`.
inline core::Vec3 alignUpToNormal(core::Vec3 normal) {
    return {std::asin(std::clamp(normal.z, -1.f, 1.f)), 0, std::atan2(-normal.x, normal.y)};
}

// Places `moving` (world transform, whose placement bounds are `bounds`) against the surface at
// `point` with outward `normal`. Axis-aligned faces keep the rotation and rest the bounds on the
// face (bottom of the bounds on the hit point for floors). Other faces align local +Y to the normal
// and rest the unit-box bottom on the point.
inline scene::Transform placeOnSurface(scene::Transform moving, const Aabb &bounds,
                                       core::Vec3 point, core::Vec3 normal) {
    if (axisAligned(normal)) {
        const auto h = halfExtents(bounds);
        const float support =
            std::abs(normal.x) * h.x + std::abs(normal.y) * h.y + std::abs(normal.z) * h.z;
        const auto pivotOffset = subtract(moving.position, center(bounds));
        moving.position = add(add(point, scale(normal, support)), pivotOffset);
        return moving;
    }
    moving.rotation = alignUpToNormal(normal);
    moving.position = add(point, scale(normal, moving.scale.y * .5f));
    return moving;
}

} // namespace fps::editor
