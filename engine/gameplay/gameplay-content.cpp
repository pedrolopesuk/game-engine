#include "engine/gameplay/gameplay-content.hpp"

#include "engine/physics/world.hpp"
#include "engine/resources/resource-manager.hpp"

#include <algorithm>
#include <deque>
#include <set>
#include <stdexcept>

namespace fps::gameplay {

template <typename T>
std::uint32_t GameplayContent::Table<T>::add(const std::string &path, T asset) {
    if (const auto found = index.find(path); found != index.end()) {
        assets[found->second - 1] = std::move(asset);
        return found->second;
    }
    paths.push_back(path);
    assets.push_back(std::move(asset));
    const auto handle = static_cast<std::uint32_t>(assets.size());
    index.emplace(path, handle);
    return handle;
}

template <typename T> std::uint32_t GameplayContent::Table<T>::find(std::string_view path) const {
    if (path.empty())
        return 0;
    const auto found = index.find(std::string(path));
    return found == index.end() ? 0 : found->second;
}

template <typename T> const T *GameplayContent::Table<T>::get(std::uint32_t handle) const {
    return handle == 0 || handle > assets.size() ? nullptr : &assets[handle - 1];
}

GameplayContent::GameplayContent(scene::ProjectSettingsAsset settings)
    : projectSettings(std::move(settings)) {
    const auto errors = scene::validate(projectSettings);
    if (!errors.empty())
        throw std::invalid_argument("project settings invalid: " + errors.front());
}

void GameplayContent::setEffectPoolScale(float scale) {
    if (!effectPoolBaseline)
        effectPoolBaseline = projectSettings;
    const auto &base = *effectPoolBaseline;
    const auto scalePool = [scale](int count, int maximum) {
        if (count <= 0)
            return 0;
        const long scaled = std::lround(static_cast<float>(count) * std::max(scale, 0.0f));
        return static_cast<int>(std::clamp<long>(scaled, 1, std::max(maximum, 1)));
    };
    projectSettings.maxTracers = scalePool(base.maxTracers, 256);
    projectSettings.maxFlashParts = scalePool(base.maxFlashParts, 64);
    projectSettings.maxParticles = scalePool(base.maxParticles, 4096);
    projectSettings.maxDecals = scalePool(base.maxDecals, 1024);
    projectSettings.maxEffectLights = scalePool(base.maxEffectLights, 64);
}

std::uint32_t GameplayContent::addMaterial(const std::string &path,
                                           scene::PhysicalMaterialAsset asset) {
    const auto handle = materials.add(path, std::move(asset));
    relink();
    return handle;
}
std::uint32_t GameplayContent::addEffect(const std::string &path, scene::EffectAsset asset) {
    const auto handle = effects.add(path, std::move(asset));
    relink();
    return handle;
}
std::uint32_t GameplayContent::addCue(const std::string &path, scene::SoundCueAsset asset) {
    const auto handle = cues.add(path, std::move(asset));
    relink();
    return handle;
}
std::uint32_t GameplayContent::addPreset(const std::string &path,
                                         scene::DestructionPresetAsset asset) {
    const auto handle = presets.add(path, std::move(asset));
    relink();
    return handle;
}

std::uint32_t GameplayContent::addProjectile(const std::string &path,
                                             scene::ProjectileAsset asset) {
    return projectiles.add(path, std::move(asset));
}

void GameplayContent::relink() {
    materialLinkTable.assign(materials.assets.size(), {});
    for (std::size_t i = 0; i < materials.assets.size(); ++i) {
        const auto &m = materials.assets[i];
        materialLinkTable[i] = {effects.find(m.impactEffect), effects.find(m.decalEffect),
                                cues.find(m.impactSound), cues.find(m.footstepSound),
                                cues.find(m.breakSound)};
    }
    presetLinkTable.assign(presets.assets.size(), {});
    for (std::size_t i = 0; i < presets.assets.size(); ++i) {
        const auto &p = presets.assets[i];
        presetLinkTable[i] = {effects.find(p.damagedEffect), effects.find(p.dentEffect),
                              effects.find(p.dustEffect), cues.find(p.breakSound)};
    }
    effectSoundTable.assign(effects.assets.size(), 0);
    for (std::size_t i = 0; i < effects.assets.size(); ++i)
        effectSoundTable[i] = cues.find(effects.assets[i].sound);
}

std::uint32_t GameplayContent::materialHandle(std::string_view path) const {
    return materials.find(path);
}
std::uint32_t GameplayContent::effectHandle(std::string_view path) const {
    return effects.find(path);
}
std::uint32_t GameplayContent::cueHandle(std::string_view path) const {
    return cues.find(path);
}
std::uint32_t GameplayContent::presetHandle(std::string_view path) const {
    return presets.find(path);
}
std::uint32_t GameplayContent::projectileHandle(std::string_view path) const {
    return projectiles.find(path);
}

const scene::PhysicalMaterialAsset *GameplayContent::material(std::uint32_t handle) const {
    return materials.get(handle);
}
const scene::EffectAsset *GameplayContent::effect(std::uint32_t handle) const {
    return effects.get(handle);
}
const scene::SoundCueAsset *GameplayContent::cue(std::uint32_t handle) const {
    return cues.get(handle);
}
const scene::DestructionPresetAsset *GameplayContent::preset(std::uint32_t handle) const {
    return presets.get(handle);
}
const scene::ProjectileAsset *GameplayContent::projectile(std::uint32_t handle) const {
    return projectiles.get(handle);
}
const std::string &GameplayContent::cuePath(std::uint32_t handle) const {
    static const std::string none;
    return handle == 0 || handle > cues.paths.size() ? none : cues.paths[handle - 1];
}

GameplayContent::MaterialLinks GameplayContent::materialLinks(std::uint32_t handle) const {
    return handle == 0 || handle > materialLinkTable.size() ? MaterialLinks{}
                                                            : materialLinkTable[handle - 1];
}
GameplayContent::PresetLinks GameplayContent::presetLinks(std::uint32_t handle) const {
    return handle == 0 || handle > presetLinkTable.size() ? PresetLinks{}
                                                          : presetLinkTable[handle - 1];
}
std::uint32_t GameplayContent::effectSound(std::uint32_t handle) const {
    return handle == 0 || handle > effectSoundTable.size() ? 0 : effectSoundTable[handle - 1];
}

std::uint32_t GameplayContent::defaultMaterial() const {
    return materials.find(projectSettings.defaultPhysicalMaterial);
}

std::uint32_t GameplayContent::materialFor(const scene::Collider &collider) const {
    if (const auto own = materials.find(collider.physicalMaterial))
        return own;
    return defaultMaterial();
}

std::uint32_t GameplayContent::materialForSurface(std::uint32_t surfaceId) const {
    return materials.get(surfaceId) ? surfaceId : defaultMaterial();
}

void GameplayContent::prepare(std::vector<scene::Entity> &entities) const {
    for (auto &entity : entities) {
        auto &collider = entity.collider;
        collider.surfaceId = materialFor(collider);
        const auto explicitHandle = materials.find(collider.physicalMaterial);
        const auto *material = materials.get(explicitHandle);
        if (!material)
            continue;
        collider.friction = material->friction;
        collider.restitution = material->restitution;
        if (collider.motion == scene::ColliderMotion::Dynamic && collider.massKg == 0)
            if (const auto mass = physics::automaticBodyMass(entity))
                collider.massKg = std::clamp(*mass / 1000.f * material->density, .01f, 100000.f);
    }
}

scene::ProjectSettingsAsset loadProjectSettings(resources::ResourceManager &resources,
                                                std::vector<std::string> &diagnostics) {
    scene::ProjectSettingsAsset settings;
    std::error_code ignored;
    if (std::filesystem::is_regular_file(resources.projectRoot() / scene::projectSettingsFile,
                                         ignored)) {
        const auto text = resources.loadText(resources::ResourceKind::ProjectSettings,
                                             scene::projectSettingsFile);
        try {
            if (!text)
                throw std::runtime_error(text.info.diagnostic.describe());
            settings = scene::parseProjectSettings(text.data->contents);
            const auto settingsId = resources.identify(resources::ResourceKind::ProjectSettings,
                                                       scene::projectSettingsFile);
            const auto addDependency = [&](resources::ResourceKind kind, const std::string &path) {
                if (!path.empty())
                    resources.registerDependency(settingsId, resources.identify(kind, path));
            };
            addDependency(resources::ResourceKind::PhysicalMaterial,
                          settings.defaultPhysicalMaterial);
            addDependency(resources::ResourceKind::Character, settings.defaultCharacter);
            addDependency(resources::ResourceKind::Weapon, settings.defaultWeapon);
            addDependency(resources::ResourceKind::VisualScript, settings.gameModeGraph);
            addDependency(resources::ResourceKind::GameMode, settings.defaultGameMode);
        } catch (const std::exception &error) {
            diagnostics.push_back(std::string(scene::projectSettingsFile) + ": " + error.what() +
                                  " (engine defaults used)");
            settings = {};
        }
    } else
        settings.antiAliasingMethodMigrated = true;
    return settings;
}

std::shared_ptr<GameplayContent>
loadGameplayContent(resources::ResourceManager &resources, std::span<const scene::Entity> entities,
                    std::span<const scene::WeaponComponent> weapons,
                    std::vector<std::string> &diagnostics) {
    auto content = std::make_shared<GameplayContent>(loadProjectSettings(resources, diagnostics));

    // Breadth-first walk over (path, extension) references; each asset is parsed once.
    std::deque<std::pair<std::string, std::string>> queue;
    std::set<std::string> visited;
    const auto push = [&](const std::string &path, const char *extension) {
        if (!path.empty() && visited.insert(path).second)
            queue.emplace_back(path, extension);
    };
    push(content->settings().defaultPhysicalMaterial, ".fpsphysmat");
    push(content->settings().damageTable, ".fpsdamage");
    for (const auto &entity : entities) {
        push(entity.collider.physicalMaterial, ".fpsphysmat");
        if (entity.destructible && entity.destructible->enabled)
            push(entity.destructible->preset, ".fpsdestruct");
        if (entity.explosive && entity.explosive->enabled) {
            push(entity.explosive->effect, ".fpsfx");
            push(entity.explosive->sound, ".fpscue");
        }
    }
    for (const auto &weapon : weapons) {
        push(weapon.projectile, ".fpsprojectile");
        for (const auto *effect :
             {&weapon.muzzleEffect, &weapon.tracerEffect, &weapon.casingEffect})
            push(*effect, ".fpsfx");
        for (const auto *cue : {&weapon.fireSound, &weapon.dryFireSound, &weapon.reloadOutSound,
                                &weapon.reloadInSound, &weapon.reloadBoltSound, &weapon.equipSound,
                                &weapon.holsterSound, &weapon.throwSound})
            push(*cue, ".fpscue");
    }
    while (!queue.empty()) {
        const auto [path, extension] = queue.front();
        queue.pop_front();
        const auto kind = extension == ".fpsphysmat"    ? resources::ResourceKind::PhysicalMaterial
                          : extension == ".fpsfx"       ? resources::ResourceKind::Effect
                          : extension == ".fpscue"      ? resources::ResourceKind::SoundCue
                          : extension == ".fpsdestruct" ? resources::ResourceKind::DestructionPreset
                          : extension == ".fpsprojectile" ? resources::ResourceKind::Projectile
                          : extension == ".fpsdamage"     ? resources::ResourceKind::DamageTable
                                                      : resources::ResourceKind::ProjectSettings;
        if (kind == resources::ResourceKind::ProjectSettings)
            continue; // only content kinds are referenced
        try {
            const auto text = resources.loadText(kind, path);
            if (!text)
                throw std::runtime_error(text.info.diagnostic.describe());
            std::vector<std::pair<std::string, std::string>> next;
            if (kind == resources::ResourceKind::PhysicalMaterial) {
                auto asset = scene::parsePhysicalMaterial(text.data->contents);
                next = scene::references(asset);
                content->addMaterial(path, std::move(asset));
            } else if (kind == resources::ResourceKind::Effect) {
                auto asset = scene::parseEffect(text.data->contents);
                next = scene::references(asset);
                content->addEffect(path, std::move(asset));
            } else if (kind == resources::ResourceKind::SoundCue) {
                content->addCue(path, scene::parseSoundCue(text.data->contents));
            } else if (kind == resources::ResourceKind::DamageTable) {
                content->setDamageTable(scene::parseDamageTable(text.data->contents));
            } else if (kind == resources::ResourceKind::Projectile) {
                auto asset = scene::parseProjectile(text.data->contents);
                next = scene::references(asset);
                content->addProjectile(path, std::move(asset));
            } else {
                auto asset = scene::parseDestructionPreset(text.data->contents);
                next = scene::references(asset);
                content->addPreset(path, std::move(asset));
            }
            for (const auto &[reference, referenceExtension] : next)
                if (referenceExtension == ".fpsfx" || referenceExtension == ".fpscue" ||
                    referenceExtension == ".fpsphysmat" || referenceExtension == ".fpsdestruct")
                    push(reference, referenceExtension == ".fpsfx"        ? ".fpsfx"
                                    : referenceExtension == ".fpscue"     ? ".fpscue"
                                    : referenceExtension == ".fpsphysmat" ? ".fpsphysmat"
                                                                          : ".fpsdestruct");
        } catch (const std::exception &error) {
            diagnostics.push_back(path + ": " + error.what());
        }
    }
    return content;
}

} // namespace fps::gameplay
