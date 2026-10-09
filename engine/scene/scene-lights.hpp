#pragma once

// Scene-side light helpers (ADR 0050): where a light actor points and which sun the level uses.
// Renderer-agnostic; the renderer converts the result into its own frame data.

#include "engine/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <span>

namespace fps::scene {

// Unit direction the light travels: the actor's local -Y axis (an unrotated light points down).
inline core::Vec3 lightForward(const Transform &transform) {
    const auto rotation = core::modelMatrix({}, {1, 1, 1}, transform.rotation);
    core::Vec3 direction{-rotation.at(0, 1), -rotation.at(1, 1), -rotation.at(2, 1)};
    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                   direction.z * direction.z);
    if (!(length > 0) || !std::isfinite(length))
        return {0, -1, 0};
    return {direction.x / length, direction.y / length, direction.z / length};
}

// First enabled Directional light among `entities`, or nullptr. Only one directional light
// drives the sun (and its single shadow map); further ones are ignored.
inline const Entity *activeDirectionalLight(std::span<const Entity> entities) {
    for (const auto &entity : entities)
        if (entity.light && entity.light->enabled && entity.light->type == LightType::Directional &&
            !lightError(*entity.light))
            return &entity;
    return nullptr;
}

// World Settings sun, replaced by the level's active Directional Light actor when one exists:
// its rotation sets the sun direction, its colour/intensity/shadow flag the sun's. Sky, ambient
// and horizon colours always come from World Settings.
inline WorldLighting effectiveWorldLighting(const WorldLighting &world,
                                            std::span<const Entity> entities) {
    const auto *sun = activeDirectionalLight(entities);
    if (!sun)
        return world;
    auto result = world;
    const auto forward = lightForward(sun->transform);
    result.sunDirection = {-forward.x, -forward.y, -forward.z};
    result.sunColor = {sun->light->color[0], sun->light->color[1], sun->light->color[2]};
    result.sunIntensity = std::clamp(sun->light->intensity, 0.f, 16.f);
    result.castShadows = sun->light->castShadows;
    return result;
}

} // namespace fps::scene
