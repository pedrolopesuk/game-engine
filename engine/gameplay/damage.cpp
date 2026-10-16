#include "engine/gameplay/damage.hpp"

#include <algorithm>
#include <cmath>

namespace fps::gameplay {

float radialDamage(float centerDamage, float distance, float radius, float falloff) {
    if (!std::isfinite(radius) || radius <= 0)
        return 0;
    if (!std::isfinite(distance) || distance < 0)
        return 0;
    if (distance >= radius)
        return 0;
    const float t = std::clamp(distance / radius, 0.0f, 1.0f);
    const float scale = falloff <= 0 ? 1.0f : std::pow(1.0f - t, falloff);
    return std::max(0.0f, centerDamage * scale);
}

namespace {
DamageEvent damageTarget(HealthTarget &target, float damage, scene::DamageType type) {
    if (!target.alive)
        return {};
    const float applied = std::max(0.0f, damage);
    target.health -= applied;
    DamageEvent event{target.entity, applied, type, false};
    if (target.health <= 0) {
        target.health = 0;
        target.alive = false;
        event.killed = true;
    }
    return event;
}
} // namespace

std::vector<DamageEvent> applyPointDamage(std::span<HealthTarget> targets, std::uint64_t entity,
                                          float damage, scene::DamageType type) {
    for (auto &target : targets)
        if (target.entity == entity)
            return {damageTarget(target, damage, type)};
    return {};
}

std::vector<DamageEvent> applyRadialDamage(std::span<HealthTarget> targets, core::Vec3 center,
                                           float radius, float damage, scene::DamageType type,
                                           float falloff) {
    std::vector<DamageEvent> events;
    for (auto &target : targets) {
        const float dx = target.position.x - center.x;
        const float dy = target.position.y - center.y;
        const float dz = target.position.z - center.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float applied = radialDamage(damage, distance, radius, falloff);
        if (applied <= 0)
            continue;
        auto event = damageTarget(target, applied, type);
        if (event.damage > 0)
            events.push_back(event);
    }
    return events;
}

} // namespace fps::gameplay
