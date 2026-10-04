#pragma once

#include "engine/core/camera.hpp"
#include "engine/core/input.hpp"
#include "engine/physics/world.hpp"
#include <cstdint>
#include <filesystem>
#include <memory>

namespace fps::gameplay {

struct PlayerConfig {
    float speed = 4;
    float sprintSpeed = 8;
    float jumpSpeed = 5;
    float gravity = 9.81f;
    float sensitivity = .0025f;
    bool invertLook = false;
};

// Reads required version-1 tuning from player.cfg inside the supplied runtime asset root.
// Unknown/duplicate/missing fields, versions, non-finite/out-of-range values fail explicitly.
PlayerConfig loadPlayerConfig(const std::filesystem::path &root);

struct PlayerFrame {
    core::Camera camera;
    physics::CharacterState state;
    std::uint64_t ticks = 0;
    double droppedSeconds = 0;
};

// Presentation look consumes each mouse count once. Simulation buffers jump/reset press
// commands until a tick, clears pending intent on focus loss, and interpolates feet for camera.
class Player {
  public:
    explicit Player(const PlayerConfig &config = {});
    ~Player();
    Player(const Player &) = delete;
    Player &operator=(const Player &) = delete;
    PlayerFrame advance(const core::InputState &input, double clampedSeconds);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::gameplay
