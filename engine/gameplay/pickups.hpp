#pragma once

// Generic pickup actors (ADR 0064): items lying in the world that a collector takes when it comes
// within their radius. Engine-owned state with no physics, renderer or FPS dependency. The owner
// decides who may collect and what happens to an item the collector cannot hold.

#include "engine/core/camera.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace fps::gameplay {

struct PickupActor {
    std::uint32_t id = 0;
    std::string itemId; // inventory item definition id
    std::uint32_t count = 1;
    core::Vec3 position{};
    float radius = 1.25f;   // collection radius (m)
    float delaySeconds = 0; // not collectable until this runs out (a dropper must step away)
};

class PickupSystem {
  public:
    // Spawns a pickup and returns its nonzero id. Throws std::invalid_argument for an empty item
    // id, a zero count, a non-finite position, a radius outside (0, 10] or a negative delay.
    std::uint32_t spawn(std::string itemId, std::uint32_t count, core::Vec3 position,
                        float radius = 1.25f, float delaySeconds = 0);

    // Counts down every pickup's delay by `seconds`, then removes and returns the collectable
    // pickups whose radius contains `point`. Non-finite or negative seconds are rejected.
    std::vector<PickupActor> collect(core::Vec3 point, float seconds);

    const std::vector<PickupActor> &actors() const noexcept {
        return actors_;
    }
    void clear() noexcept {
        actors_.clear();
    }

  private:
    std::vector<PickupActor> actors_;
    std::uint32_t nextId_ = 1;
};

} // namespace fps::gameplay
