#pragma once

// Generic point/radial damage application (ADR 0064). This is a small, engine-owned gameplay
// system with no physics, renderer or FPS dependency: a consumer supplies a set of damageable
// targets and receives deterministic damage events. Projectiles, hitscan weapons, explosions and
// future melee/traps all route through the same functions.

#include "engine/core/camera.hpp"
#include "engine/scene/gameplay-assets.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace fps::gameplay {

// One damageable target. Positions are only required for radial damage; point damage ignores them.
struct HealthTarget {
    std::uint64_t entity = 0;
    core::Vec3 position{};
    float health = 0;
    float maxHealth = 0;
    bool alive = true;
};

struct DamageEvent {
    std::uint64_t entity = 0;
    float damage = 0;
    scene::DamageType type = scene::DamageType::Bullet;
    bool killed = false;
};

// Radial falloff (ADR 0064): damage at `distance` metres from a blast of `radius` with exponent
// `falloff`. 0 exponent keeps full damage everywhere inside the radius; distances at or beyond the
// radius fall to zero. Non-finite or non-positive radii return 0.
float radialDamage(float centerDamage, float distance, float radius, float falloff);

// Applies point damage to one target. Damaged and killed events are returned; targets already
// dead or unknown are ignored.
std::vector<DamageEvent> applyPointDamage(std::span<HealthTarget> targets, std::uint64_t entity,
                                          float damage, scene::DamageType type);

// Applies `radialDamage` to every live target within `radius` of `center`.
std::vector<DamageEvent> applyRadialDamage(std::span<HealthTarget> targets, core::Vec3 center,
                                           float radius, float damage, scene::DamageType type,
                                           float falloff);

} // namespace fps::gameplay
