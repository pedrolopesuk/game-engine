#pragma once

#include "engine/core/camera.hpp"
#include <memory>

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

// Main-thread, independent arena world with a 1.8 m tall/0.3 m radius standing capsule.
// Explicit RAII lease owns process-global Jolt registration; no library types escape.
class World {
  public:
    explicit World(const CharacterSettings &settings = {});
    ~World();
    World(const World &) = delete;
    World &operator=(const World &) = delete;
    // Exactly one 60 Hz tick. Horizontal velocity is world-space m/s; jump is one command,
    // consumed even when rejected in air. Gravity/collision are always simulated.
    void step(core::Vec3 horizontalVelocity, bool jump);
    void reset();
    CharacterState state() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::physics
