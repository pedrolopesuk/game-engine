#pragma once

// Editor viewport icons (ADR 0050), the equivalent of Unreal's actor sprites/billboards: actors
// without a visible mesh (lights, sound emitters, empty actors) get a screen-facing icon at their
// position so they can be seen and clicked. Icons are drawn as an overlay on top of the scene, so
// a click on an icon selects it before mesh picking. Pure geometry here (unit-tested); drawing
// lives in the editor. Also provides the wire shapes drawn for a selected light or emitter.

#include "projects/fps-editor/viewport-tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace fps::editor {

enum class ViewportIconKind : std::uint8_t {
    Actor,
    AudioEmitter,
    DirectionalLight,
    PointLight,
    SpotLight,
};

// Icon for a resolved (Blueprint-applied) entity, or nullopt when its mesh already shows it.
// Lights win over sound emitters; any other mesh-less actor gets the generic actor icon.
inline std::optional<ViewportIconKind> iconKind(const scene::Entity &resolved) {
    if (resolved.light) {
        switch (resolved.light->type) {
        case scene::LightType::Directional:
            return ViewportIconKind::DirectionalLight;
        case scene::LightType::Spot:
            return ViewportIconKind::SpotLight;
        case scene::LightType::Point:
            return ViewportIconKind::PointLight;
        }
    }
    if (resolved.audio)
        return ViewportIconKind::AudioEmitter;
    if (!resolved.mesh)
        return ViewportIconKind::Actor;
    return std::nullopt;
}

struct ViewportIcon {
    std::uint64_t id = 0;
    ViewportIconKind kind = ViewportIconKind::Actor;
    Point centre;
    float depth = 0; // view-space distance along the camera forward axis
    float half = 0;  // half the icon's side in pixels
};

inline constexpr float viewportIconHalfSize = 14;

// Projects every resolved entity that needs an icon into the viewport. Icons behind the camera
// or outside the viewport are dropped; the result is ordered far to near (draw order).
inline std::vector<ViewportIcon> layoutIcons(std::span<const scene::Entity> resolved,
                                             const core::Camera &camera, Viewport viewport,
                                             float half = viewportIconHalfSize) {
    std::vector<ViewportIcon> icons;
    const auto ahead = forward(camera);
    for (const auto &entity : resolved) {
        const auto kind = iconKind(entity);
        if (!kind)
            continue;
        const float depth = dot(subtract(entity.transform.position, camera.position), ahead);
        if (depth <= camera.nearPlane)
            continue;
        const auto point = project(camera, viewport, entity.transform.position);
        if (!point || point->x < viewport.x - half || point->y < viewport.y - half ||
            point->x > viewport.x + viewport.width + half ||
            point->y > viewport.y + viewport.height + half)
            continue;
        icons.push_back({entity.id, *kind, *point, depth, half});
    }
    std::stable_sort(icons.begin(), icons.end(),
                     [](const auto &left, const auto &right) { return left.depth > right.depth; });
    return icons;
}

// The nearest icon whose square contains `pointer`, or nullopt.
inline std::optional<std::uint64_t> pickIcon(std::span<const ViewportIcon> icons, Point pointer) {
    const ViewportIcon *best = nullptr;
    for (const auto &icon : icons) {
        if (std::abs(pointer.x - icon.centre.x) > icon.half ||
            std::abs(pointer.y - icon.centre.y) > icon.half)
            continue;
        if (!best || icon.depth < best->depth)
            best = &icon;
    }
    if (!best)
        return std::nullopt;
    return best->id;
}

// World-space circle of `radius` around `centre` in the plane perpendicular to `axis`.
inline std::vector<core::Vec3> wireCircle(core::Vec3 centre, core::Vec3 axis, float radius,
                                          int segments = 48) {
    const auto basis = ringBasis(axis);
    std::vector<core::Vec3> points;
    points.reserve(static_cast<std::size_t>(segments) + 1);
    for (int step = 0; step <= segments; ++step) {
        const float angle = static_cast<float>(step) * 6.2831853f / static_cast<float>(segments);
        points.push_back(add(centre, add(scale(basis[0], std::cos(angle) * radius),
                                         scale(basis[1], std::sin(angle) * radius))));
    }
    return points;
}

// Three axis-aligned great circles: a wire sphere (point light radius, audio attenuation).
inline std::array<std::vector<core::Vec3>, 3> wireSphere(core::Vec3 centre, float radius) {
    return {wireCircle(centre, {1, 0, 0}, radius), wireCircle(centre, {0, 1, 0}, radius),
            wireCircle(centre, {0, 0, 1}, radius)};
}

// Spot cone: the rim circle at `length` along `direction` with half angle `degrees`, plus four
// apex-to-rim edges. Returns {rim, edges as segment pairs}.
inline std::pair<std::vector<core::Vec3>, std::vector<std::pair<core::Vec3, core::Vec3>>>
wireCone(core::Vec3 apex, core::Vec3 direction, float length, float degrees) {
    const float radians = std::clamp(degrees, 0.f, 89.f) * 3.14159265f / 180;
    const float rimDistance = length * std::cos(radians);
    const float rimRadius = length * std::sin(radians);
    const auto centre = add(apex, scale(direction, rimDistance));
    auto rim = wireCircle(centre, direction, rimRadius);
    std::vector<std::pair<core::Vec3, core::Vec3>> edges;
    const auto basis = ringBasis(direction);
    for (const auto &side : {basis[0], basis[1], scale(basis[0], -1), scale(basis[1], -1)})
        edges.emplace_back(apex, add(centre, scale(side, rimRadius)));
    return {std::move(rim), std::move(edges)};
}

} // namespace fps::editor
