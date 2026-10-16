#include "engine/gameplay/pickups.hpp"

#include <cmath>
#include <stdexcept>

namespace fps::gameplay {

std::uint32_t PickupSystem::spawn(std::string itemId, std::uint32_t count, core::Vec3 position,
                                  float radius, float delaySeconds) {
    if (itemId.empty())
        throw std::invalid_argument("pickup needs an item id");
    if (count == 0)
        throw std::invalid_argument("pickup needs at least one item");
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
        throw std::invalid_argument("pickup position must be finite");
    if (!std::isfinite(radius) || radius <= 0 || radius > 10)
        throw std::invalid_argument("pickup radius must be within (0, 10] metres");
    if (!std::isfinite(delaySeconds) || delaySeconds < 0)
        throw std::invalid_argument("pickup delay must be finite and non-negative");
    PickupActor actor;
    actor.id = nextId_++;
    actor.itemId = std::move(itemId);
    actor.count = count;
    actor.position = position;
    actor.radius = radius;
    actor.delaySeconds = delaySeconds;
    actors_.push_back(std::move(actor));
    return actors_.back().id;
}

std::vector<PickupActor> PickupSystem::collect(core::Vec3 point, float seconds) {
    if (!std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("pickup collection needs a finite non-negative step");
    std::vector<PickupActor> taken;
    for (auto it = actors_.begin(); it != actors_.end();) {
        it->delaySeconds = std::max(0.0f, it->delaySeconds - seconds);
        const float dx = it->position.x - point.x;
        const float dy = it->position.y - point.y;
        const float dz = it->position.z - point.z;
        if (it->delaySeconds <= 0 && dx * dx + dy * dy + dz * dz <= it->radius * it->radius) {
            taken.push_back(std::move(*it));
            it = actors_.erase(it);
        } else {
            ++it;
        }
    }
    return taken;
}

} // namespace fps::gameplay
