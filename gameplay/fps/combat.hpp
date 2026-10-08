#pragma once

#include "engine/core/camera.hpp"
#include "engine/physics/world.hpp"
#include "engine/scene/game-object-components.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fps::gameplay {

// Version-1 weapon.cfg compatibility reader. New authored weapons use GameObjectBlueprint assets.
scene::WeaponComponent loadWeaponConfig(const std::filesystem::path &root);

struct WeaponState {
    int magazine = 0;
    int reserve = 0;
    bool reloading = false;
    float reloadRemaining = 0;
    float cooldownRemaining = 0;
};

struct TargetState {
    std::uint32_t id = 0;
    float health = 0;
    float maxHealth = 0;
    bool alive = false;
};

struct CombatEvents {
    int shots = 0;
    int hits = 0;
    int kills = 0;
    float lastHitDistance = 0;
    bool startedReload = false;
    struct Hit {
        std::uint32_t target = 0;
        float damage = 0;
    };
    std::vector<Hit> damageEvents;
    // Presentation only (tracers/impacts): where each shot of this tick ended. `hit` is false
    // when the ray reached the weapon range without touching anything.
    struct Shot {
        core::Vec3 end;
        bool hit = false;
    };
    std::vector<Shot> shotEnds;
};

// Deterministic hitscan combat advanced one fixed tick at a time. Fire cadence, ammo and
// reload are simulation-time driven, never frame-rate driven. Damage is applied once per
// valid target hit; world geometry blocks the shot.
class Combat {
  public:
    // Default-constructs an inactive combat with a single placeholder target; assign a configured
    // Combat before use. Needed so owners can build the world/combat in separate steps.
    Combat();
    Combat(const scene::WeaponComponent &config, std::vector<float> targetHealth);
    // Scene-authored targets keep their explicit ids so hitscan hits (and the HUD) stay aligned.
    Combat(const scene::WeaponComponent &config, std::vector<TargetState> targets);
    CombatEvents tick(const physics::World &world, core::Vec3 origin, core::Vec3 forward,
                      bool fireHeld, bool reloadPressed, float seconds);
    const WeaponState &weapon() const;
    const std::vector<TargetState> &targets() const;
    void reset();

  private:
    scene::WeaponComponent config;
    WeaponState state;
    std::vector<TargetState> targetList;
};

} // namespace fps::gameplay
