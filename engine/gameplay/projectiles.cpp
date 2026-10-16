#include "engine/gameplay/projectiles.hpp"

#include <algorithm>
#include <cmath>

namespace fps::gameplay {
namespace {

core::Vec3 normalize(core::Vec3 value) {
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length <= 1e-6f)
        return {0, 0, -1};
    return {value.x / length, value.y / length, value.z / length};
}

float length(core::Vec3 value) {
    return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
}

float dot(core::Vec3 left, core::Vec3 right) {
    return left.x * right.x + left.y * right.y + left.z * right.z;
}

ProjectileEvent impact(const ProjectileState &round, const physics::RayHit &hit) {
    ProjectileEvent event;
    event.kind = ProjectileEvent::Kind::Impact;
    event.projectile = round.id;
    event.position = hit.point;
    event.normal = hit.normal;
    event.entity = hit.entity;
    event.target = hit.target;
    event.surfaceId = hit.surfaceId;
    event.damage = round.asset.damage;
    event.damageType = round.asset.damageType;
    event.radialRadius = round.asset.radialRadius;
    event.radialFalloff = round.asset.radialFalloff;
    event.impulse = round.asset.impulse;
    return event;
}

} // namespace

ProjectileSystem::ProjectileSystem(std::uint32_t capacity) : slots(capacity), free(capacity) {
    for (std::uint32_t index = 0; index < capacity; ++index)
        free[index] = index;
}

std::uint32_t ProjectileSystem::spawn(core::Vec3 origin, core::Vec3 direction,
                                      const scene::ProjectileAsset &asset) {
    if (free.empty())
        return 0;
    const std::uint32_t slot = free.back();
    free.pop_back();
    auto &round = slots[slot];
    round.id = nextId++;
    round.asset = asset;
    round.position = origin;
    round.velocity = {direction.x * asset.speed, direction.y * asset.speed,
                      direction.z * asset.speed};
    round.age = 0;
    round.fuseRemaining = asset.fuse > 0 ? asset.fuse : -1;
    round.bounces = 0;
    round.penetrated = false;
    round.alive = true;
    return round.id;
}

void ProjectileSystem::advance(physics::World &world, float seconds, float worldGravity,
                               std::vector<ProjectileEvent> &events) {
    if (!std::isfinite(seconds) || seconds <= 0)
        return;
    for (auto &round : slots) {
        if (!round.alive)
            continue;
        round.age += seconds;
        if (round.age > round.asset.lifetime) {
            round.alive = false;
            free.push_back(static_cast<std::uint32_t>(&round - slots.data()));
            events.push_back({ProjectileEvent::Kind::Expired, round.id, round.position});
            continue;
        }
        if (round.fuseRemaining >= 0) {
            round.fuseRemaining -= seconds;
            if (round.fuseRemaining <= 0) {
                round.alive = false;
                free.push_back(static_cast<std::uint32_t>(&round - slots.data()));
                ProjectileEvent event;
                event.kind = ProjectileEvent::Kind::Fuse;
                event.projectile = round.id;
                event.position = round.position;
                event.damage = round.asset.damage;
                event.damageType = round.asset.damageType;
                event.radialRadius = round.asset.radialRadius;
                event.radialFalloff = round.asset.radialFalloff;
                event.impulse = round.asset.impulse;
                events.push_back(event);
                continue;
            }
        }

        // Explicit Euler: gravity along the world vertical axis, then exponential drag.
        round.velocity.y -= worldGravity * round.asset.gravityScale * seconds;
        if (round.asset.drag > 0)
            round.velocity = {round.velocity.x * std::exp(-round.asset.drag * seconds),
                              round.velocity.y * std::exp(-round.asset.drag * seconds),
                              round.velocity.z * std::exp(-round.asset.drag * seconds)};

        const core::Vec3 step{round.velocity.x * seconds, round.velocity.y * seconds,
                              round.velocity.z * seconds};
        const float distance = length(step);
        if (distance <= 1e-6f)
            continue;
        const core::Vec3 direction = normalize(step);

        const auto hit = world.raycast(round.position, direction, distance);
        if (!hit) {
            round.position = {round.position.x + step.x, round.position.y + step.y,
                              round.position.z + step.z};
            continue;
        }

        events.push_back(impact(round, *hit));

        // One-shot physical-material penetration (ADR 0064): probe past the entry face and cast
        // back for the exit face. Success keeps the round travelling through the material.
        if (!round.penetrated && round.asset.penetrationDepth > 0) {
            const float depth = round.asset.penetrationDepth;
            const core::Vec3 probe{hit->point.x + direction.x * depth,
                                   hit->point.y + direction.y * depth,
                                   hit->point.z + direction.z * depth};
            const auto back = world.raycast(probe, {-direction.x, -direction.y, -direction.z},
                                            depth, physics::QueryFilter{});
            if (back && back->entity == hit->entity && back->distance >= 1e-3f) {
                const float exit = back->distance - .001f;
                round.position = {probe.x - direction.x * exit, probe.y - direction.y * exit,
                                  probe.z - direction.z * exit};
                round.penetrated = true;
                continue;
            }
        }

        if (round.bounces < round.asset.bounces) {
            const float alongNormal = dot(round.velocity, hit->normal);
            round.velocity = {round.velocity.x - 2 * alongNormal * hit->normal.x,
                              round.velocity.y - 2 * alongNormal * hit->normal.y,
                              round.velocity.z - 2 * alongNormal * hit->normal.z};
            round.position = {hit->point.x + hit->normal.x * .001f,
                              hit->point.y + hit->normal.y * .001f,
                              hit->point.z + hit->normal.z * .001f};
            ++round.bounces;
            continue;
        }

        round.position = hit->point;
        round.alive = false;
        free.push_back(static_cast<std::uint32_t>(&round - slots.data()));
    }
}

void ProjectileSystem::reset() {
    free.resize(slots.size());
    for (std::size_t index = 0; index < slots.size(); ++index) {
        slots[index] = {};
        free[index] = static_cast<std::uint32_t>(index);
    }
    nextId = 1;
}

const std::vector<ProjectileState> &ProjectileSystem::projectiles() const {
    return slots;
}

std::size_t ProjectileSystem::active() const {
    return std::count_if(slots.begin(), slots.end(),
                         [](const ProjectileState &round) { return round.alive; });
}

} // namespace fps::gameplay
