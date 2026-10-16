#pragma once

// Generic pooled projectile simulation (ADR 0064). A projectile is a data-driven point ballistics
// state advanced one fixed tick at a time over `physics::World` raycasts: gravity, drag, lifetime,
// surface bounce, one-shot physical-material penetration and a fuse. On each surface contact or
// fuse expiry the system emits a `ProjectileEvent`; the consumer applies point/radial damage with
// `gameplay::DamageSystem` and spawns `.fpsfx`/`.fpscue`/destruction responses, so projectiles
// reuse the existing effect and destruction content instead of owning it.

#include "engine/physics/world.hpp"
#include "engine/scene/gameplay-assets.hpp"

#include <cstdint>
#include <vector>

namespace fps::gameplay {

struct ProjectileState {
    std::uint32_t id = 0;
    scene::ProjectileAsset asset; // immutable snapshot of the authored ballistics/damage
    core::Vec3 position{};
    core::Vec3 velocity{};
    float age = 0;
    float fuseRemaining = -1; // -1 = no fuse
    int bounces = 0;
    bool penetrated = false; // this round has already passed through one surface
    bool resting = false;    // a fused round that ran out of bounces waits at rest for its fuse
    bool alive = false;
};

struct ProjectileEvent {
    enum class Kind : std::uint8_t { Impact, Fuse, Expired };
    Kind kind = Kind::Expired;
    std::uint32_t projectile = 0;
    core::Vec3 position{};
    core::Vec3 normal{0, 1, 0};
    std::uint64_t entity = 0;
    std::uint32_t target = 0;
    std::uint32_t surfaceId = 0;
    float damage = 0;
    scene::DamageType damageType = scene::DamageType::Bullet;
    float radialRadius = 0;
    float radialFalloff = 1;
    float impulse = 0;
    // True when the round carries a fuse (grenade). Fused rounds bounce off surfaces and only
    // detonate on fuse expiry; unfused rounds detonate on their first impact.
    bool fused = false;
    std::string impactSound; // .fpscue of the round (empty = silent)
};

// Predicted flight path for a throw (ADR 0064 throw arc preview): the origin followed by the
// points the round visits in `seconds` of simulated flight, sampled every `step` seconds with the
// same gravity and drag as ProjectileSystem. The path ends at the first world surface it touches.
// Non-finite or non-positive timing returns just the origin.
std::vector<core::Vec3> throwArcPreview(physics::World &world, core::Vec3 origin,
                                        core::Vec3 direction, const scene::ProjectileAsset &asset,
                                        float worldGravity, float seconds, float step);

class ProjectileSystem {
  public:
    explicit ProjectileSystem(std::uint32_t capacity = 64);

    // Spawns a round at `origin` along the normalized `direction`. Returns a nonzero stable id,
    // or 0 when the pool is full. No allocation happens after construction.
    std::uint32_t spawn(core::Vec3 origin, core::Vec3 direction,
                        const scene::ProjectileAsset &asset);

    // Advances every live round by `seconds` (a fixed simulation step). `worldGravity` is the
    // vertical gravity magnitude (m/s^2). Contact/fuse/expiry events append to `events`.
    void advance(physics::World &world, float seconds, float worldGravity,
                 std::vector<ProjectileEvent> &events);

    void reset();
    // Live rounds only (dead slots are skipped), for rendering and debugging.
    std::vector<ProjectileState> liveProjectiles() const;
    const std::vector<ProjectileState> &projectiles() const;
    std::size_t active() const;

  private:
    std::vector<ProjectileState> slots;
    std::vector<std::uint32_t> free;
    std::uint32_t nextId = 1;
};

} // namespace fps::gameplay
