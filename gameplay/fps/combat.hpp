#pragma once

#include "engine/core/camera.hpp"
#include "engine/gameplay/damage.hpp"
#include "engine/physics/world.hpp"
#include "engine/scene/game-object-components.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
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
    // ADR 0064: live spread (radians) and the deterministic accumulated recoil (radians) applied
    // to the aim direction. These are simulation state, not authored data.
    float spread = 0;
    float recoilPitch = 0;
    float recoilYaw = 0;
    bool tacticalReload = false; // the current reload keeps rounds in the magazine
};

struct TargetState {
    std::uint32_t id = 0;
    float health = 0;
    float maxHealth = 0;
    bool alive = false;
    core::Vec3 position{}; // world position; used by radial damage (projectile explosions)
};

// Audio a gameplay action asks for this advance (ADR 0064 per-weapon feedback): a weapon raised or
// lowered, a grenade thrown, a projectile impact or detonation. `cue` is a project-relative .fpscue
// (empty = silent); `position` is the world point it plays at when set, the viewer otherwise.
struct WeaponCue {
    enum class Kind : std::uint8_t { Equip, Holster, Throw, Impact };
    Kind kind = Kind::Equip;
    std::string cue;
    std::optional<core::Vec3> position;
};

struct CombatEvents {
    int shots = 0;
    int hits = 0;
    int kills = 0;
    float lastHitDistance = 0;
    bool startedReload = false;
    // The trigger was pressed (not held) with an empty magazine and no reload running.
    bool dryFire = false;
    struct Hit {
        std::uint32_t target = 0;
        float damage = 0;
        scene::DamageType type = scene::DamageType::Bullet;
        bool killed = false; // this hit defeated the target
    };
    std::vector<Hit> damageEvents;
    // Presentation/physics feedback (tracers, impacts, impulses; ADR 0046): where each shot of
    // this tick ended. `hit` is false when the ray reached the weapon range without touching
    // anything; the remaining fields describe the surface that was hit.
    struct Shot {
        core::Vec3 end;
        bool hit = false;
        core::Vec3 direction{0, 0, -1}; // unit ray direction
        core::Vec3 normal{0, 1, 0};     // surface normal facing the shooter
        std::uint64_t entity = 0;       // scene entity hit (0 = none/arena)
        std::uint32_t surfaceId = 0;    // physics material surface id
        std::uint32_t target = 0;       // damageable target id hit (0 = world geometry)
        bool damaged = false;           // a live target took damage from this shot
        // Penetration (ADR 0048): a segment after the round passed through a surface whose
        // Physical Material allows it. It shares the original shot (no new muzzle effects) and
        // carries the remaining damage fraction.
        bool continued = false;
        float damageScale = 1;
    };
    std::vector<Shot> shotEnds;
};

// Linear impulse (kg m/s) a rifle bullet imparts to a dynamic body of `mass` kg along the unit
// shot `direction` (ADR 0046). Light props get a strong shove, heavy ones a nudge: the velocity
// change is 14 / sqrt(mass) m/s clamped to 0.25..6 m/s. Zero for non-finite or non-positive mass.
core::Vec3 shotImpulse(core::Vec3 direction, float mass);

// Applies shotImpulse at each hit point to the Dynamic body it hit; static, kinematic and
// target-only bodies are left alone. Returns how many bodies were pushed.
int applyShotImpulses(physics::World &world, const CombatEvents &events);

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
    // Bullet penetration per runtime surface slot (index = physics surface id; slot 0 is the
    // project default material). Depth is metres of material passed, damage the fraction kept.
    struct Penetration {
        float depth = 0;
        float damage = .5f;
    };
    void setPenetration(std::vector<Penetration> bySurface);
    const WeaponState &weapon() const;
    const std::vector<TargetState> &targets() const;
    void reset();
    // Restores one defeated target to full health (a respawned match bot; ADR 0065).
    bool reviveTarget(std::uint32_t id);
    // Swaps the active weapon (ADR 0064 loadouts). `saved` restores the magazine, reserve and
    // spread of a weapon held earlier; without it the new weapon starts full. Targets are kept.
    void setWeapon(const scene::WeaponComponent &weaponConfig,
                   const std::optional<WeaponState> &saved = std::nullopt);
    const scene::WeaponComponent &weaponConfig() const {
        return config;
    }

    // Projectile delivery hook (ADR 0064). When `fireMode` is Projectile, each round is handed
    // to this callback (origin, world direction with spread and recoil applied) instead of being
    // raycast here. The callback owns the ballistic simulation; Combat only drives cadence, ammo
    // and the deterministic aim kick. Leave empty for hitscan-only consumers.
    using ProjectileSpawn = std::function<void(core::Vec3 origin, core::Vec3 direction)>;
    void setProjectileSpawn(ProjectileSpawn spawn);

    // Spends one round outside the fire cadence (grenade throws). Applies the weapon's spread and
    // recoil to `forward` and returns the launch direction, or nothing when reloading, empty or
    // still cooling down. Cadence, ammo and recoil state update exactly as for a fired round.
    std::optional<core::Vec3> consumeRound(core::Vec3 forward);

    // Damage type multipliers for targets (ADR 0064 .fpsdamage), indexed by scene::DamageType.
    void setTargetDamageScale(const std::array<float, 5> &scale);
    float targetScaleFor(scene::DamageType type) const noexcept {
        const auto index = static_cast<std::size_t>(type);
        return index < targetDamageScale.size() ? targetDamageScale[index] : 1.0f;
    }

    // Damage to damageable targets from projectile impacts (ADR 0064). Point damage hits one
    // target by id; radial damage uses each target's position with falloff. Returned events list
    // every target damaged, with `killed` set for targets this damage defeated.
    std::vector<DamageEvent> damageTargetPoint(std::uint32_t target, float damage,
                                               scene::DamageType type);
    std::vector<DamageEvent> damageTargetRadial(core::Vec3 center, float radius, float damage,
                                                scene::DamageType type, float falloff);

  private:
    scene::WeaponComponent config;
    WeaponState state;
    std::vector<TargetState> targetList;
    std::vector<Penetration> penetration;
    ProjectileSpawn projectileSpawn;
    std::array<float, 5> targetDamageScale{1, 1, 1, 1, 1};
    std::uint32_t randomState = 0x9E37'79B9u; // deterministic spread generator (ADR 0064)
    int pendingBurst = 0;                     // rounds remaining in the current burst
    bool triggerHeld = false;
};

} // namespace fps::gameplay
