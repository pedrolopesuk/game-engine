#pragma once

// Resolves `.fpsitem` assets (ADR 0064) and the weapon blueprints they reference into a Player
// weapon loadout. Shared by the sandbox and editor Play so both run the same weapon switching.

#include "gameplay/fps/player.hpp"

#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace fps::resources {
class ResourceManager;
}

namespace fps::gameplay {

// Project-relative `.fpsitem` assets the starter scenes carry. Until a project-settings field can
// name a loadout, this is the single place that lists the starter weapons.
inline const std::array<std::filesystem::path, 2> starterWeaponItems{"items/rifle-a.fpsitem",
                                                                     "items/rifle-b.fpsitem"};

// Loads each item and its weapon blueprint. Items that fail to load, lack a weapon slot or lack
// a weapon blueprint are skipped and described in `diagnostics`; the result may be empty.
std::vector<WeaponLoadoutEntry> loadWeaponLoadout(resources::ResourceManager &resources,
                                                  std::span<const std::filesystem::path> items,
                                                  std::vector<std::string> &diagnostics);

} // namespace fps::gameplay
