#pragma once

#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-components.hpp"
#include "engine/scene/scene.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fps::scene {

// .fpsobj version 2 adds the destructible component (ADR 0047); version 1 still loads.
inline constexpr std::uint32_t gameObjectFormatVersion = 2;

struct GameObjectBlueprint {
    std::string displayName;
    std::vector<GameObjectComponent> components;
    bool operator==(const GameObjectBlueprint &) const = default;
};

struct GameObjectDiagnostic {
    std::string code;
    std::string message;
};

struct ResolvedGameObject {
    resources::ResourceId resource;
    std::string displayName;
    std::vector<GameObjectComponent> components;
};

struct ResolvedGameObjectInstance {
    Entity entity; // Retains scene identity, hierarchy and instance Transform.
    ResolvedGameObject composition;
};

std::vector<GameObjectDiagnostic> validate(const GameObjectBlueprint &blueprint);
void saveGameObjectBlueprint(const std::filesystem::path &path,
                             const GameObjectBlueprint &blueprint);
GameObjectBlueprint loadGameObjectBlueprint(resources::ResourceManager &resources,
                                            const std::filesystem::path &relativePath);
ResolvedGameObject resolveGameObjectInstance(resources::ResourceManager &resources,
                                             const std::filesystem::path &relativePath,
                                             const GameObjectOverrides &overrides = {});
ResolvedGameObjectInstance resolveGameObjectInstance(resources::ResourceManager &resources,
                                                     const Entity &instance);
WeaponComponent loadWeaponComponent(resources::ResourceManager &resources,
                                    const std::filesystem::path &relativePath,
                                    const GameObjectOverrides &overrides = {});

} // namespace fps::scene
