#pragma once

#include "engine/physics/world.hpp"
#include "engine/scene/scene.hpp"
#include <span>

namespace fps::gameplay {

// Shared Play-mode write-back of simulated physics poses (editor Play and sandbox). Only position
// and rotation are replaced; authored scale and every other field stay untouched. Callers apply
// these to a runtime copy, never to the authored document, so stopping Play restores the scene.

// Flat world-space runtime entities (Scene::worldEntities() / resolved Blueprint instances).
// Returns how many entities were updated.
std::size_t applyBodyTransforms(std::span<scene::Entity> worldEntities,
                                std::span<const physics::BodyTransform> bodies);
// Hierarchical runtime scene; parented entities keep their parent and receive a local transform
// equivalent to the simulated world pose. Poses the TRS boundary cannot represent are skipped.
std::size_t applyBodyTransforms(scene::Scene &runtime,
                                std::span<const physics::BodyTransform> bodies);

} // namespace fps::gameplay
