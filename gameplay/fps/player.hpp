#pragma once

#include "engine/core/camera.hpp"
#include "engine/core/input.hpp"
#include "engine/gameplay/damage.hpp"
#include "engine/gameplay/destruction.hpp"
#include "engine/gameplay/gameplay-content.hpp"
#include "engine/gameplay/inventory.hpp"
#include "engine/gameplay/pickups.hpp"
#include "engine/gameplay/projectiles.hpp"
#include "engine/physics/world.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/combat.hpp"
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace fps::gameplay {

struct PlayerConfig {
    core::Vec3 spawn{0, 0, 3};
    float speed = 4;
    float sprintSpeed = 8;
    float jumpSpeed = 5;
    float gravity = 9.81f;
    float sensitivity = .0025f;
    bool invertLook = false;
    // Shared movement policy values. Legacy player.cfg leaves these at behavior-preserving
    // defaults.
    float acceleration = 0;
    float deceleration = 0;
    float airControl = 1;
    float stepHeight = 0;
    float maxSlopeDegrees = 45;
    bool enableCombat = true;
    float capsuleRadius = .3f;
    float capsuleHeight = 1.8f;
    scene::MovementMode movementMode = scene::MovementMode::Walk;
    float pickupRadius = 1.25f; // metres from the feet at which weapon pickups are taken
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
    // Runtime destruction (ADR 0047/0048): entities the runtime replaced (hide these from the
    // authored scene), entities destroyed so far, render entities for damaged copies, cell runs
    // and debris, and this advance's events, sounds, effects and explosions.
    struct Destruction {
        std::vector<std::uint64_t> hidden;
        std::vector<std::uint64_t> broken;
        std::vector<scene::Entity> debris;
        std::vector<DestructionEvent> events;
        std::vector<audio::SoundRequest> sounds;
        std::vector<vfx::EffectSpawn> effects;
        std::vector<ExplosionEvent> explosions;
    } destruction;
    // ADR 0064 weapon loadout: the weapon in hand and whether it can fire this tick (false while
    // a holster or equip transition runs). Empty equippedWeapon when no loadout is installed.
    std::string equippedWeapon;
    bool weaponReady = true;
    // Display name of the weapon being fired (WeaponComponent name) and its live spread in radians
    // (ADR 0064 HUD bindings). Empty name when no weapon is equipped.
    std::string equippedWeaponName;
    // ADR 0064 projectiles and grenades. `projectileEvents` are this advance's impacts and fuse
    // detonations (apps spawn their effect and sound responses); `targetDamage` is the damage
    // they applied to targets; `projectilePositions` are the rounds still in flight for rendering.
    // While a grenade cooks, `grenadeCooking` is true with its `grenadeCookSeconds` and the
    // predicted `throwArc` (origin first) for the throw preview.
    std::vector<ProjectileEvent> projectileEvents;
    std::vector<DamageEvent> targetDamage;
    std::vector<core::Vec3> projectilePositions;
    bool grenadeCooking = false;
    float grenadeCookSeconds = 0;
    std::vector<core::Vec3> throwArc;
    // Weapon audio requested by this advance (equip, holster, throw, impact); see WeaponCue.
    std::vector<WeaponCue> weaponCues;
    // ADR 0064 presentation hooks: the holster/equip phase and seconds left in it (drive raise and
    // lower animations), items collected this advance, and the pickups still lying in the world.
    WeaponSwitchPhase switchPhase = WeaponSwitchPhase::Idle;
    float switchSecondsRemaining = 0;
    std::vector<std::string> pickedUp;
    std::vector<PickupActor> pickups;
};

// One weapon the player carries (ADR 0064). `item` is the inventory definition (weaponSlot must be
// 1..9); `weapon` is the resolved WeaponComponent fired while it is equipped; `count` is how many
// are carried at spawn.
struct WeaponLoadoutEntry {
    gameplay::ItemDefinition item;
    scene::WeaponComponent weapon;
    std::uint32_t count = 1;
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
    // `content` (ADR 0048) supplies physical materials (surfaces, friction, penetration,
    // damage resistances) and destruction presets; without it no surface is assigned and
    // nothing is destructible.
    Player(std::span<const scene::Entity> entities, const PlayerConfig &config = {},
           const scene::WeaponComponent &weapon = {}, const scene::WorldPhysics &worldPhysics = {},
           std::shared_ptr<const GameplayContent> content = nullptr);
    ~Player();
    Player(const Player &) = delete;
    Player &operator=(const Player &) = delete;
    PlayerFrame advance(const core::InputState &input, double clampedSeconds);
    physics::World &physicsWorld() noexcept;
    const physics::World &physicsWorld() const noexcept;
    // Damages destructibles around `center` (explosions; ADR 0047). Returns how many were hit.
    // Installs the carried weapons and selects the lowest bucket. Replaces any previous loadout and
    // is reinstalled on Reset. Throws std::invalid_argument for empty, duplicate or invalid
    // entries.
    void setWeaponLoadout(std::vector<WeaponLoadoutEntry> entries);

    // Damages the player (ADR 0065). Returns true when this damage defeats it; the next advance
    // reports alive = false. Invulnerable and already defeated players take no damage.
    // Restores a defeated scene target (a respawned match bot) to full health; false for unknown
    // ids.
    bool reviveTarget(std::uint32_t id);
    // Current health (0 when defeated).
    int health() const noexcept;
    bool applyDamage(float amount, bool invulnerable = false);
    // Typed player damage: the project's .fpsdamage `player` multiplier for `type` scales it
    // before health is reduced. Every source (bot fire, projectiles, explosions) uses this path.
    bool applyDamage(float amount, scene::DamageType type, bool invulnerable = false);
    // The .fpsdamage `player` multiplier for `type`: the factor applyDamage scales incoming damage
    // by.
    float incomingScale(scene::DamageType type) const;
    // ADR 0064 pickups. Dropping puts the equipped weapon on the floor at the feet (collectable
    // again after a short delay); returns false when no weapon is equipped. spawnWeaponPickup
    // places a weapon the player can collect; `entry` is what the collector receives. Placed
    // pickups survive Reset (they are restored to their spot); `radius` 0 = PlayerConfig radius.
    bool dropEquippedWeapon();
    void spawnWeaponPickup(WeaponLoadoutEntry entry, core::Vec3 position, std::uint32_t count = 1,
                           float radius = 0);
    int applyRadialDamage(core::Vec3 center, float radius, float damage,
                          scene::DamageType type = scene::DamageType::Explosive, float falloff = 1);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace fps::gameplay
