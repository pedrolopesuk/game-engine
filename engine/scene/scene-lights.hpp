#pragma once

// Scene-side light helpers (ADR 0050, ADR 0051): where a light actor points, which Directional
// lights light the level and which one is the sun, the Sky Light that replaces World Settings
// ambient, and the human-readable warnings the editor shows for ambiguous setups. Renderer-
// agnostic; the renderer converts the result into its own frame data.

#include "engine/scene/scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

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

// Directional lights that light a level at once: the primary sun plus up to three more.
inline constexpr std::size_t maxDirectionalLights = 4;

// True for an enabled light of `type` whose fields are valid.
inline bool activeLight(const Entity &entity, LightType type) {
    return entity.light && entity.light->enabled && entity.light->type == type &&
           !lightError(*entity.light);
}

// Which Directional lights light the level and which Sky Light replaces World Settings ambient.
// Pointers refer into the span given to `gatherLightingSetup` and are valid while it is.
struct LightingSetup {
    // Primary / Atmosphere Sun: the first enabled Directional light marked `atmosphereSun`, else
    // the first enabled one. It replaces the World Settings sun and owns the sun shadow map.
    const Entity *sun = nullptr;
    // Further Directional lights (entity order) that light the scene without shadows.
    std::array<const Entity *, maxDirectionalLights - 1> extraDirectional{};
    std::size_t extraCount = 0;
    std::size_t directionalCount = 0;    // every enabled valid Directional light in the level
    std::size_t ignoredDirectional = 0;  // beyond maxDirectionalLights: not used at all
    std::size_t atmosphereSunMarks = 0;  // Directional lights with atmosphereSun set
    const Entity *sky = nullptr;         // first enabled Sky Light
    std::size_t skyCount = 0;            // every enabled valid Sky Light
    std::vector<const Entity *> ignored; // the Directional lights counted by ignoredDirectional
};

inline LightingSetup gatherLightingSetup(std::span<const Entity> entities) {
    LightingSetup setup;
    std::vector<const Entity *> directional;
    for (const auto &entity : entities) {
        if (activeLight(entity, LightType::Directional)) {
            directional.push_back(&entity);
            if (entity.light->atmosphereSun)
                ++setup.atmosphereSunMarks;
        } else if (activeLight(entity, LightType::Sky)) {
            if (!setup.sky)
                setup.sky = &entity;
            ++setup.skyCount;
        }
    }
    setup.directionalCount = directional.size();
    if (directional.empty())
        return setup;
    std::size_t primary = 0;
    for (std::size_t index = 0; index < directional.size(); ++index)
        if (directional[index]->light->atmosphereSun) {
            primary = index;
            break;
        }
    setup.sun = directional[primary];
    for (std::size_t index = 0; index < directional.size(); ++index) {
        if (index == primary)
            continue;
        if (setup.extraCount < setup.extraDirectional.size())
            setup.extraDirectional[setup.extraCount++] = directional[index];
        else
            setup.ignored.push_back(directional[index]);
    }
    setup.ignoredDirectional = setup.ignored.size();
    return setup;
}

// First enabled Directional light that is the sun (see LightingSetup::sun), or nullptr.
inline const Entity *activeDirectionalLight(std::span<const Entity> entities) {
    return gatherLightingSetup(entities).sun;
}

// The upper/lower hemisphere ambient a Sky Light produces. "Captured scene" uses the World
// Settings sky gradient (the mean of horizon and zenith, halved to ambient scale) tinted by the
// light colour; "specified colour" uses the light colour. Both scale by intensity, clamped to the
// World Settings colour range 0..4.
inline void skyLightAmbient(const WorldLighting &world, const LightComponent &sky,
                            core::Vec3 &upper, core::Vec3 &lower) {
    const auto clamp = [](float value) { return std::clamp(value, 0.f, 4.f); };
    const core::Vec3 gradient{(world.horizonColor.x + world.zenithColor.x) * .25f,
                              (world.horizonColor.y + world.zenithColor.y) * .25f,
                              (world.horizonColor.z + world.zenithColor.z) * .25f};
    const bool captured = sky.skySource == SkyLightSource::CapturedScene;
    upper = {clamp((captured ? gradient.x * sky.color[0] : sky.color[0]) * sky.intensity),
             clamp((captured ? gradient.y * sky.color[1] : sky.color[1]) * sky.intensity),
             clamp((captured ? gradient.z * sky.color[2] : sky.color[2]) * sky.intensity)};
    lower = {clamp(sky.lowerColor[0] * sky.intensity), clamp(sky.lowerColor[1] * sky.intensity),
             clamp(sky.lowerColor[2] * sky.intensity)};
}

// What sky reflections see (ADR 0054), matching the Sky Light's ambient source: the World
// Settings gradient (ground = horizon haze) without a Sky Light; tinted by colour x intensity for
// "captured scene"; the light colour above and its lower colour below for "specified colour".
struct ReflectionSky {
    core::Vec3 horizon;
    core::Vec3 zenith;
    core::Vec3 ground;
};
inline ReflectionSky reflectionSky(const WorldLighting &world, const LightingSetup &setup) {
    ReflectionSky result{
        world.horizonColor,
        world.zenithColor,
        {world.horizonColor.x * .82f, world.horizonColor.y * .82f, world.horizonColor.z * .82f}};
    if (!setup.sky || !setup.sky->light)
        return result;
    const auto &sky = *setup.sky->light;
    const auto scaled = [&](float value, std::size_t channel) {
        return std::clamp(value * sky.color[channel] * sky.intensity, 0.f, 4.f);
    };
    if (sky.skySource == SkyLightSource::SpecifiedColor) {
        const core::Vec3 upper{scaled(1, 0), scaled(1, 1), scaled(1, 2)};
        result.horizon = result.zenith = upper;
        result.ground = {std::clamp(sky.lowerColor[0] * sky.intensity, 0.f, 4.f),
                         std::clamp(sky.lowerColor[1] * sky.intensity, 0.f, 4.f),
                         std::clamp(sky.lowerColor[2] * sky.intensity, 0.f, 4.f)};
        return result;
    }
    const auto tint = [&](const core::Vec3 &value) {
        return core::Vec3{scaled(value.x, 0), scaled(value.y, 1), scaled(value.z, 2)};
    };
    return {tint(result.horizon), tint(result.zenith), tint(result.ground)};
}

// World Settings, replaced by the level's lights: the primary Directional Light sets the sun
// direction, colour, intensity and shadow flag; a Sky Light replaces the hemispheric ambient.
// Horizon and zenith (the sky gradient) always come from World Settings.
inline WorldLighting effectiveWorldLighting(const WorldLighting &world,
                                            const LightingSetup &setup) {
    auto result = world;
    if (const auto *sun = setup.sun) {
        const auto forward = lightForward(sun->transform);
        result.sunDirection = {-forward.x, -forward.y, -forward.z};
        result.sunColor = {sun->light->color[0], sun->light->color[1], sun->light->color[2]};
        result.sunIntensity = std::clamp(sun->light->intensity, 0.f, 16.f);
        result.castShadows = sun->light->castShadows;
    }
    if (const auto *sky = setup.sky)
        skyLightAmbient(world, *sky->light, result.skyAmbient, result.groundAmbient);
    return result;
}

inline WorldLighting effectiveWorldLighting(const WorldLighting &world,
                                            std::span<const Entity> entities) {
    return effectiveWorldLighting(world, gatherLightingSetup(entities));
}

namespace detail {
inline std::string actorName(const Entity &entity) {
    return entity.name.empty() ? "Actor " + std::to_string(entity.id) : entity.name;
}
} // namespace detail

// Level lighting warnings, one line each (Output Log / Map Check). Empty when the setup is
// unambiguous. Nothing here is silent: every light that is not used or is demoted is named.
inline std::vector<std::string> lightingDiagnostics(const LightingSetup &setup) {
    std::vector<std::string> messages;
    if (setup.directionalCount > 1 && setup.sun) {
        messages.push_back("Multiple directional lights: " + detail::actorName(*setup.sun) +
                           " is the sun; others light without shadows");
        if (setup.atmosphereSunMarks > 1)
            messages.push_back("Multiple directional lights are marked Atmosphere Sun: " +
                               detail::actorName(*setup.sun) + " (the first) is used");
    }
    if (!setup.ignored.empty()) {
        std::string names;
        for (const auto *entity : setup.ignored)
            names += (names.empty() ? "" : ", ") + detail::actorName(*entity);
        messages.push_back("Directional light limit: only " + std::to_string(maxDirectionalLights) +
                           " are used; ignored: " + names);
    }
    if (setup.skyCount > 1 && setup.sky)
        messages.push_back("Multiple Sky Lights: " + detail::actorName(*setup.sky) +
                           " is used; others are ignored");
    return messages;
}

inline std::vector<std::string> lightingDiagnostics(std::span<const Entity> entities) {
    return lightingDiagnostics(gatherLightingSetup(entities));
}

// Details-panel warning for one light actor, or empty when it needs none.
inline std::string lightWarning(const Entity &entity, const LightingSetup &setup) {
    if (!entity.light || !entity.light->enabled)
        return {};
    if (entity.light->type == LightType::Directional && setup.directionalCount > 1 && setup.sun) {
        if (&entity == setup.sun || entity.id == setup.sun->id)
            return "Multiple directional lights: this light is the sun; others light without "
                   "shadows.";
        for (const auto *ignored : setup.ignored)
            if (ignored->id == entity.id)
                return "Directional light limit reached: this light is ignored (" +
                       std::to_string(maxDirectionalLights) + " are used).";
        return "Multiple directional lights: " + detail::actorName(*setup.sun) +
               " is the sun; this light lights without shadows.";
    }
    if (entity.light->type == LightType::Sky && setup.skyCount > 1 && setup.sky &&
        setup.sky->id != entity.id)
        return "Multiple Sky Lights: " + detail::actorName(*setup.sky) +
               " is used; this one is ignored.";
    return {};
}

} // namespace fps::scene
