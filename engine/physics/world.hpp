#pragma once

#include "engine/core/camera.hpp"
#include "engine/scene/scene.hpp"
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace fps::physics {

struct CharacterSettings {
    core::Vec3 spawn{0, 0, 3};
    float gravity = 9.81f;
    float jumpSpeed = 5;
};

struct CharacterState {
    core::Vec3 feet;
    core::Vec3 velocity;
    bool grounded = false;
};

struct RayHit {
    core::Vec3 point;
    float distance = 0;
    // 0 = world geometry blocked the shot; nonzero = damageable target id.
    std::uint32_t target = 0;
    // Stable scene entity id that produced the hit, when the world was built from a scene.
    std::uint64_t entity = 0;
};

// Main-thread world with a 1.8 m tall/0.3 m radius standing capsule. Bodies come either from the
// built-in arena (sandbox) or from a scene document (editor), where each collider-enabled entity
// becomes one box/sphere/capsule body. Explicit RAII lease owns process-global Jolt registration;
// no library types escape.
class World {
  public:
    explicit World(const CharacterSettings &settings = {});
    // Builds static/kinematic/dynamic bodies plus query/target bodies from scene entities. The
    // collider is placed at the entity transform; shapes are authored in the entity's local scale.
    explicit World(std::span<const scene::Entity> entities, const CharacterSettings &settings = {});
    ~World();
    World(const World &) = delete;
    World &operator=(const World &) = delete;
    // Exactly one 60 Hz tick. Horizontal velocity is world-space m/s; jump is one command,
    // consumed even when rejected in air. Gravity/collision are always simulated.
    void step(core::Vec3 horizontalVelocity, bool jump);
    void reset();
    CharacterState state() const;
    // Nearest hit along normalized direction up to maxDistance; world targets report their id.
    std::optional<RayHit> raycast(core::Vec3 origin, core::Vec3 direction, float maxDistance) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::physics
