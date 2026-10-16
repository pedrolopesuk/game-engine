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

// One explicit-Euler ballistics step: gravity along the world vertical axis, then exponential drag.
void applyBallistics(core::Vec3 &velocity, const scene::ProjectileAsset &asset, float worldGravity,
                     float seconds) {
    velocity.y -= worldGravity * asset.gravityScale * seconds;
    if (asset.drag > 0) {
        const float damping = std::exp(-asset.drag * seconds);
        velocity = {velocity.x * damping, velocity.y * damping, velocity.z * damping};
    }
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
    event.fused = round.asset.fuse > 0;
    event.impactSound = round.asset.impactSound;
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
    round.resting = false;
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
                event.fused = true;
                event.impactSound = round.asset.impactSound;
                events.push_back(event);
                continue;
            }
        }

        if (round.resting)
            continue;
        applyBallistics(round.velocity, round.asset, worldGravity, seconds);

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

        if (round.asset.fuse > 0) {
            // A fused round with no bounces left comes to rest on the surface and detonates on
            // fuse.
            round.velocity = {0, 0, 0};
            round.position = {hit->point.x + hit->normal.x * .001f,
                              hit->point.y + hit->normal.y * .001f,
                              hit->point.z + hit->normal.z * .001f};
            round.resting = true;
            continue;
        }
        round.position = hit->point;
        round.alive = false;
        free.push_back(static_cast<std::uint32_t>(&round - slots.data()));
    }
}

std::vector<core::Vec3> throwArcPreview(physics::World &world, core::Vec3 origin,
                                        core::Vec3 direction, const scene::ProjectileAsset &asset,
                                        float worldGravity, float seconds, float step) {
    std::vector<core::Vec3> path{origin};
    if (!std::isfinite(seconds) || !std::isfinite(step) || seconds <= 0 || step <= 0)
        return path;
    core::Vec3 position = origin;
    core::Vec3 velocity{direction.x * asset.speed, direction.y * asset.speed,
                        direction.z * asset.speed};
    const float duration = std::min(seconds, asset.lifetime);
    for (float elapsed = 0; elapsed + 1e-6f < duration;) {
        const float dt = std::min(step, duration - elapsed);
        elapsed += dt;
        applyBallistics(velocity, asset, worldGravity, dt);
        const core::Vec3 move{velocity.x * dt, velocity.y * dt, velocity.z * dt};
        const float distance = length(move);
        if (distance <= 1e-6f)
            continue;
        const core::Vec3 heading = normalize(move);
        if (const auto hit = world.raycast(position, heading, distance)) {
            path.push_back(hit->point);
            break;
        }
        position = {position.x + move.x, position.y + move.y, position.z + move.z};
        path.push_back(position);
    }
    return path;
}

void ProjectileSystem::reset() {
    free.resize(slots.size());
    for (std::size_t index = 0; index < slots.size(); ++index) {
        slots[index] = {};
        free[index] = static_cast<std::uint32_t>(index);
    }
    nextId = 1;
}

std::vector<ProjectileState> ProjectileSystem::liveProjectiles() const {
    std::vector<ProjectileState> live;
    for (const auto &round : slots)
        if (round.alive)
            live.push_back(round);
    return live;
}

const std::vector<ProjectileState> &ProjectileSystem::projectiles() const {
    return slots;
}

std::size_t ProjectileSystem::active() const {
    return std::count_if(slots.begin(), slots.end(),
                         [](const ProjectileState &round) { return round.alive; });
}

} // namespace fps::gameplay
