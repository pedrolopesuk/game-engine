#pragma once

// Render entities for gameplay state that has no authored mesh (ADR 0064 part 4): rounds in flight,
// the grenade throw arc while cooking, and world weapon pickups. Each marker is a small built-in
// cube tinted by its role, rebuilt every frame from the player's frame. Sandbox and editor Play
// append the result to the scene they render, so both show the same markers.

#include "engine/scene/scene.hpp"
#include "gameplay/fps/player.hpp"

#include <vector>

namespace fps::gameplay {

// Builds the markers for `frame`: a bright cube per live round, a dimmer cube per arc sample while
// a grenade cooks, and a larger cube per world pickup. Ids are unique within one call and never
// collide with authored entity ids (they sit in the top of the id space).
std::vector<scene::Entity> worldMarkers(const PlayerFrame &frame);

} // namespace fps::gameplay
