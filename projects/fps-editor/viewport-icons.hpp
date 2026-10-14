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
    SkyLight,
    PostProcessVolume,
    PlayerStart,
};

// Icon for a resolved (Blueprint-applied) entity, or nullopt when its mesh already shows it.
// Lights win over sound emitters; any other mesh-less actor gets the generic actor icon.
inline std::optional<ViewportIconKind> iconKind(const scene::Entity &resolved) {
    if (resolved.playerStart)
        return ViewportIconKind::PlayerStart;
    if (resolved.light) {
        switch (resolved.light->type) {
        case scene::LightType::Directional:
            return ViewportIconKind::DirectionalLight;
        case scene::LightType::Spot:
            return ViewportIconKind::SpotLight;
        case scene::LightType::Point:
            return ViewportIconKind::PointLight;
        case scene::LightType::Sky:
            return ViewportIconKind::SkyLight;
        }
    }
    if (resolved.audio)
        return ViewportIconKind::AudioEmitter;
    if (resolved.postProcessVolume)
        return ViewportIconKind::PostProcessVolume;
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
    // Hidden behind scene geometry (ADR 0051): drawn faded and not clickable, like an Unreal
    // billboard failing the depth test.
    bool occluded = false;
};

inline constexpr float viewportIconHalfSize = 14;

// True when `box` hides points behind it: an opaque, non-effect mesh actor.
inline bool occludesIcons(const scene::Entity &box) {
    return box.mesh && box.tint[3] >= 0.99f && box.tint[3] <= 1.5f;
}

// Whether the segment from `eye` to `target` is blocked by the bounding box of a mesh actor
// (the same oriented unit boxes mesh picking uses, so what you cannot click you also cannot see
// through). The CPU ray test is robust where a GPU depth readback would lag a frame and need a
// per-icon sync: it works with any camera, in the editor viewport, and is unit tested.
// `ignoreId` is the icon's own actor. A box that contains the icon (a light inside its own
// fixture) or the eye (camera inside a room slab) never occludes. `margin` metres in front of
// the target are ignored so a light resting on a surface stays visible.
inline bool iconOccluded(core::Vec3 eye, core::Vec3 target,
                         std::span<const scene::Entity> occluders, std::uint64_t ignoreId,
                         float margin = 0.05f) {
    const auto toTarget = subtract(target, eye);
    const float distance = std::sqrt(dot(toTarget, toTarget));
    if (!(distance > margin))
        return false;
    const Ray ray{eye, scale(toTarget, 1.0f / distance)};
    const auto inside = [](const scene::Transform &transform, core::Vec3 point) {
        const auto rotation = core::modelMatrix({}, {1, 1, 1}, transform.rotation);
        const auto offset = subtract(point, transform.position);
        const core::Vec3 local{rotation.at(0, 0) * offset.x + rotation.at(1, 0) * offset.y +
                                   rotation.at(2, 0) * offset.z,
                               rotation.at(0, 1) * offset.x + rotation.at(1, 1) * offset.y +
                                   rotation.at(2, 1) * offset.z,
                               rotation.at(0, 2) * offset.x + rotation.at(1, 2) * offset.y +
                                   rotation.at(2, 2) * offset.z};
        return std::abs(local.x) <= std::abs(transform.scale.x) * .5f &&
               std::abs(local.y) <= std::abs(transform.scale.y) * .5f &&
               std::abs(local.z) <= std::abs(transform.scale.z) * .5f;
    };
    for (const auto &box : occluders) {
        if (box.id == ignoreId || !occludesIcons(box))
            continue;
        if (inside(box.transform, eye) || inside(box.transform, target))
            continue;
        if (const auto hit = intersectBox(ray, box.transform, 0);
            hit && hit->distance > 0 && hit->distance < distance - margin)
            return true;
    }
    return false;
}

// Projects every resolved entity that needs an icon into the viewport. Icons behind the camera
// or outside the viewport are dropped; the result is ordered far to near (draw order). With
// `depthTest` (the default) icons hidden behind mesh actors of `resolved` are flagged occluded.
inline std::vector<ViewportIcon> layoutIcons(std::span<const scene::Entity> resolved,
                                             const core::Camera &camera, Viewport viewport,
                                             float half = viewportIconHalfSize,
                                             bool depthTest = true) {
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
        // Orthographic views look along parallel rays: the "eye" of this icon is straight back
        // along the view direction, not the camera position.
        const auto eye = camera.orthographic
                             ? subtract(entity.transform.position, scale(ahead, depth))
                             : camera.position;
        const bool hidden =
            depthTest && iconOccluded(eye, entity.transform.position, resolved, entity.id);
        icons.push_back({entity.id, *kind, *point, depth, half, hidden});
    }
    std::stable_sort(icons.begin(), icons.end(),
                     [](const auto &left, const auto &right) { return left.depth > right.depth; });
    return icons;
}

// The nearest visible icon whose square contains `pointer`, or nullopt. Occluded icons are not
// clickable: the click falls through to whatever is in front of them.
inline std::optional<std::uint64_t> pickIcon(std::span<const ViewportIcon> icons, Point pointer) {
    const ViewportIcon *best = nullptr;
    for (const auto &icon : icons) {
        if (icon.occluded || std::abs(pointer.x - icon.centre.x) > icon.half ||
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

// Twelve transformed edges of the unit box, used to show a Box Post Process Volume's bounds.
inline std::array<std::pair<core::Vec3, core::Vec3>, 12>
wireBox(const scene::Transform &transform) {
    const auto matrix = core::modelMatrix(transform.position, transform.scale, transform.rotation);
    const auto point = [&](float x, float y, float z) {
        return core::Vec3{
            matrix.at(0, 0) * x + matrix.at(0, 1) * y + matrix.at(0, 2) * z + matrix.at(0, 3),
            matrix.at(1, 0) * x + matrix.at(1, 1) * y + matrix.at(1, 2) * z + matrix.at(1, 3),
            matrix.at(2, 0) * x + matrix.at(2, 1) * y + matrix.at(2, 2) * z + matrix.at(2, 3)};
    };
    const std::array<core::Vec3, 8> corners{point(-.5f, -.5f, -.5f), point(.5f, -.5f, -.5f),
                                            point(.5f, .5f, -.5f),   point(-.5f, .5f, -.5f),
                                            point(-.5f, -.5f, .5f),  point(.5f, -.5f, .5f),
                                            point(.5f, .5f, .5f),    point(-.5f, .5f, .5f)};
    constexpr std::array<std::pair<unsigned, unsigned>, 12> edges{{{0, 1},
                                                                   {1, 2},
                                                                   {2, 3},
                                                                   {3, 0},
                                                                   {4, 5},
                                                                   {5, 6},
                                                                   {6, 7},
                                                                   {7, 4},
                                                                   {0, 4},
                                                                   {1, 5},
                                                                   {2, 6},
                                                                   {3, 7}}};
    std::array<std::pair<core::Vec3, core::Vec3>, 12> result{};
    for (std::size_t index = 0; index < edges.size(); ++index)
        result[index] = {corners[edges[index].first], corners[edges[index].second]};
    return result;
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
