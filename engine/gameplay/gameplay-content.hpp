#pragma once

#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/scene.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fps::resources {
class ResourceManager;
}

namespace fps::gameplay {

// Runtime view of the project's data-driven gameplay content (ADR 0048): every Physical Material,
// Effect, Sound Cue and Destruction Preset the level and weapons reference, parsed once at Play
// start and addressed by small integer handles (0 = none) so per-frame code never hashes paths.
// Immutable while a session runs; shared by the simulation and presentation layers.
class GameplayContent {
  public:
    explicit GameplayContent(scene::ProjectSettingsAsset settings = {});

    // ADR 0064 damage types: the .fpsdamage multipliers this session applies (defaults to 1).
    void setDamageTable(scene::DamageTableAsset table) {
        damages = std::move(table);
    }
    const scene::DamageTableAsset &damageTable() const noexcept {
        return damages;
    }

    const scene::ProjectSettingsAsset &settings() const noexcept {
        return projectSettings;
    }

    // Effects scalability (ADR 0053): scales the FX pool sizes (tracers, flash parts, particles,
    // decals, effect lights) relative to the project's own values; 1 restores them. Always
    // derived from the settings the content was created with, so calls do not compound. Call
    // before a session starts: the effect system sizes its pools from these settings.
    void setEffectPoolScale(float scale);

    // Registration (loader and tests). Re-adding a path replaces its asset and keeps its handle.
    std::uint32_t addMaterial(const std::string &path, scene::PhysicalMaterialAsset asset);
    std::uint32_t addEffect(const std::string &path, scene::EffectAsset asset);
    std::uint32_t addCue(const std::string &path, scene::SoundCueAsset asset);
    std::uint32_t addPreset(const std::string &path, scene::DestructionPresetAsset asset);
    std::uint32_t addProjectile(const std::string &path, scene::ProjectileAsset asset);

    std::uint32_t materialHandle(std::string_view path) const;
    std::uint32_t effectHandle(std::string_view path) const;
    std::uint32_t cueHandle(std::string_view path) const;
    std::uint32_t presetHandle(std::string_view path) const;
    std::uint32_t projectileHandle(std::string_view path) const;

    const scene::PhysicalMaterialAsset *material(std::uint32_t handle) const;
    const scene::EffectAsset *effect(std::uint32_t handle) const;
    const scene::SoundCueAsset *cue(std::uint32_t handle) const;
    const scene::DestructionPresetAsset *preset(std::uint32_t handle) const;
    const scene::ProjectileAsset *projectile(std::uint32_t handle) const;
    const std::string &cuePath(std::uint32_t handle) const;
    std::size_t cueCount() const noexcept {
        return cues.assets.size();
    }
    std::size_t materialCount() const noexcept {
        return materials.assets.size();
    }

    // Handles of the assets a material / preset / effect references, resolved at registration.
    struct MaterialLinks {
        std::uint32_t impactEffect = 0, decalEffect = 0;
        std::uint32_t impactSound = 0, footstepSound = 0, breakSound = 0;
    };
    struct PresetLinks {
        std::uint32_t damagedEffect = 0, dentEffect = 0, dustEffect = 0, breakSound = 0;
    };
    MaterialLinks materialLinks(std::uint32_t handle) const;
    PresetLinks presetLinks(std::uint32_t handle) const;
    std::uint32_t effectSound(std::uint32_t handle) const;

    // The project's default material (0 when the settings name none or it failed to load).
    std::uint32_t defaultMaterial() const;
    // A collider's material: its own reference, otherwise the project default. Never guessed
    // from names, meshes or textures.
    std::uint32_t materialFor(const scene::Collider &collider) const;
    // Material for a runtime surface slot reported by physics (0 = project default).
    std::uint32_t materialForSurface(std::uint32_t surfaceId) const;

    // Writes each collider's runtime surface slot. Explicitly referenced materials also supply
    // friction, restitution and (Dynamic automatic mass) density.
    void prepare(std::vector<scene::Entity> &entities) const;

  private:
    template <typename T> struct Table {
        std::vector<std::string> paths;
        std::vector<T> assets;
        std::unordered_map<std::string, std::uint32_t> index;
        std::uint32_t add(const std::string &path, T asset);
        std::uint32_t find(std::string_view path) const;
        const T *get(std::uint32_t handle) const;
    };
    void relink();

    scene::ProjectSettingsAsset projectSettings;
    scene::DamageTableAsset damages;
    std::optional<scene::ProjectSettingsAsset> effectPoolBaseline;
    Table<scene::PhysicalMaterialAsset> materials;
    Table<scene::EffectAsset> effects;
    Table<scene::SoundCueAsset> cues;
    Table<scene::DestructionPresetAsset> presets;
    Table<scene::ProjectileAsset> projectiles;
    std::vector<MaterialLinks> materialLinkTable;
    std::vector<PresetLinks> presetLinkTable;
    std::vector<std::uint32_t> effectSoundTable;
};

// Reads assets/project.fpssettings; defaults when absent. An unreadable or invalid file yields
// the defaults and a line in `diagnostics`.
scene::ProjectSettingsAsset loadProjectSettings(resources::ResourceManager &resources,
                                                std::vector<std::string> &diagnostics);

// Loads assets/project.fpssettings (defaults when absent) and every content asset reachable from
// the entities' colliders, destructibles and explosives and from the weapons. Missing or invalid
// assets are reported in `diagnostics` and left unresolved (handle 0); they never abort Play.
std::shared_ptr<GameplayContent>
loadGameplayContent(resources::ResourceManager &resources, std::span<const scene::Entity> entities,
                    std::span<const scene::WeaponComponent> weapons,
                    std::vector<std::string> &diagnostics);

} // namespace fps::gameplay
