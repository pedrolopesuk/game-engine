#pragma once

#include "engine/core/camera.hpp"
#include "engine/core/input.hpp"
#include "engine/physics/world.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/combat.hpp"
#include "gameplay/fps/destruction.hpp"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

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
    WeaponState weapon;
    std::vector<TargetState> targets;
    CombatEvents combat;
    std::uint64_t ticks = 0;
    double droppedSeconds = 0;
    int health = 100;
    bool alive = true;
    // Latest dynamic/kinematic scene body poses after this advance (see body-sync.hpp).
    std::vector<physics::BodyTransform> bodies;
    // Runtime destruction (ADR 0047): every entity broken so far (hide these), live debris and
    // particle render entities, and this advance's break events and sounds.
    struct Destruction {
        std::vector<std::uint64_t> broken;
        std::vector<scene::Entity> debris;
        std::vector<BreakEvent> breaks;
        std::vector<SoundRequest> sounds;
    } destruction;
};

// Presentation look consumes each mouse count once. Simulation buffers jump/reset press
// commands until a tick, clears pending intent on focus loss, and interpolates feet for camera.
// Hitscan combat ticks on the same fixed step so cadence/ammo never depend on render rate.
class Player {
  public:
    explicit Player(const PlayerConfig &config = {}, const scene::WeaponComponent &weapon = {});
    // Runs over world-space colliders/targets instead of the built-in arena. Resolve an authored
    // hierarchy with Scene::worldEntities() before passing this standalone runtime snapshot.
    // worldPhysics carries the scene's World Settings gravity/air density (ADR 0039) so editor
    // Play and the sandbox build the physics world through this one shared path.
    Player(std::span<const scene::Entity> entities, const PlayerConfig &config = {},
           const scene::WeaponComponent &weapon = {}, const scene::WorldPhysics &worldPhysics = {});
    ~Player();
    Player(const Player &) = delete;
    Player &operator=(const Player &) = delete;
    PlayerFrame advance(const core::InputState &input, double clampedSeconds);
    // Damages destructibles around `center` (explosions; ADR 0047). Returns how many were hit.
    int applyRadialDamage(core::Vec3 center, float radius, float damage);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::gameplay
