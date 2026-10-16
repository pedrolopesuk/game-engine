#pragma once

// Resolves `.fpsitem` assets (ADR 0064) and the weapon blueprints they reference into a Player
// weapon loadout. Shared by the sandbox and editor Play so both run the same weapon switching.

#include "gameplay/fps/player.hpp"

#include <span>
#include <string>
#include <vector>

namespace fps::resources {
class ResourceManager;
}

namespace fps::gameplay {

// Loads each project-relative `.fpsitem` (the project's default loadout, ADR 0064) and its weapon
// blueprint. Items that fail to load, lack a weapon slot or lack a weapon blueprint are skipped and
// described in `diagnostics`; the result may be empty.
std::vector<WeaponLoadoutEntry> loadWeaponLoadout(resources::ResourceManager &resources,
                                                  std::span<const std::string> items,
                                                  std::vector<std::string> &diagnostics);

} // namespace fps::gameplay
