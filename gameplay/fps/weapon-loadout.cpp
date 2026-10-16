#include "gameplay/fps/weapon-loadout.hpp"

#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/gameplay-assets.hpp"

#include <exception>
#include <filesystem>

namespace fps::gameplay {

std::vector<WeaponLoadoutEntry> loadWeaponLoadout(resources::ResourceManager &resources,
                                                  std::span<const std::string> items,
                                                  std::vector<std::string> &diagnostics) {
    std::vector<WeaponLoadoutEntry> entries;
    for (const auto &item : items) {
        const std::filesystem::path path(item);
        const auto label = path.generic_string();
        const auto snapshot = resources.loadText(resources::ResourceKind::Item, path);
        if (!snapshot || !snapshot.data) {
            diagnostics.push_back(label + ": " + snapshot.info.diagnostic.describe());
            continue;
        }
        try {
            const auto asset = scene::parseItem(snapshot.data->contents);
            if (asset.weaponSlot == 0) {
                diagnostics.push_back(label + ": item is not a weapon (weapon-slot 0)");
                continue;
            }
            if (asset.worldObject.empty()) {
                diagnostics.push_back(label + ": weapon item needs a world-object blueprint");
                continue;
            }
            WeaponLoadoutEntry entry;
            entry.item.id = label;
            entry.item.displayName = asset.name;
            entry.item.maxStack = static_cast<std::uint32_t>(asset.maxStack);
            entry.item.weaponSlot = static_cast<std::uint32_t>(asset.weaponSlot);
            entry.item.equipSeconds = asset.equipSeconds;
            entry.item.holsterSeconds = asset.holsterSeconds;
            entry.weapon = scene::loadWeaponComponent(resources, asset.worldObject);
            entries.push_back(std::move(entry));
        } catch (const std::exception &error) {
            diagnostics.push_back(label + ": " + error.what());
        }
    }
    return entries;
}

void spawnScenePickups(Player &player, std::span<const scene::Entity> entities,
                       resources::ResourceManager &resources,
                       std::vector<std::string> &diagnostics) {
    for (const auto &entity : entities) {
        if (!entity.pickup)
            continue;
        const std::vector<std::string> items{entity.pickup->item};
        std::vector<std::string> itemDiagnostics;
        const auto entries = loadWeaponLoadout(resources, items, itemDiagnostics);
        diagnostics.insert(diagnostics.end(), itemDiagnostics.begin(), itemDiagnostics.end());
        if (entries.empty())
            continue;
        player.spawnWeaponPickup(entries.front(), entity.transform.position,
                                 static_cast<std::uint32_t>(entity.pickup->count),
                                 entity.pickup->radius);
    }
}

} // namespace fps::gameplay
