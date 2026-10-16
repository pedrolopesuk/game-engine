#pragma once

#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-components.hpp"
#include "engine/scene/scene.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fps::scene {

// .fpsobj version 2 adds the destructible component (ADR 0047). Version 3 (ADR 0048) keys
// component fields by name, replaces collider surface ids with physical-material references,
// turns destructible tuning into a preset reference and adds the explosive component and the
// weapon effect/sound references. Versions 1 and 2 migrate on load.
// v4 (ADR 0050) adds the `light` component; v3 documents migrate unchanged. v5 (ADR 0051) adds
// the light fields shadow-bias, shadow-slope-bias, atmosphere-sun, sky-source and lower-color and
// the `sky` light type; v4 documents migrate unchanged (omitted fields keep their defaults).
// v6 (ADR 0053) adds the light fields dynamic-shadow-distance, num-cascades,
// cascade-distribution-exponent and cascade-transition-fraction; v5 documents migrate unchanged.
// v7 (ADR 0054) adds the mesh `material` field; v6 migrates unchanged. v8 (ADR 0057) adds
// CharacterComponent, CameraComponent and MovementComponent; v7 files migrate unchanged. v9
// (ADR 0058) adds PostProcessVolumeComponent; v8 files migrate unchanged. v10 (ADR 0064) extends
// WeaponComponent with fire modes, ammo/projectile references, reload modes and spread/recoil;
// v9 files migrate unchanged (the new weapon fields keep their behavior-preserving defaults).
inline constexpr std::uint32_t gameObjectFormatVersion = 10;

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
