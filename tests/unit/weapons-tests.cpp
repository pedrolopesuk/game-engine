#include "engine/gameplay/damage.hpp"
#include "engine/gameplay/projectiles.hpp"
#include "engine/physics/world.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "gameplay/fps/combat.hpp"
#include "gameplay/fps/player.hpp"
#include "gameplay/graph-runtime.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Function> void rejects(Function function, const char *message) {
    try {
        function();
    } catch (const std::exception &error) {
        if (std::string(error.what()).find(message) != std::string::npos)
            return;
        throw std::runtime_error("wrong rejection diagnostic");
    }
    throw std::runtime_error("invalid weapons data was accepted");
}

bool close(float left, float right, float epsilon = 1e-3f) {
    return std::abs(left - right) <= epsilon;
}

bool closeVec(fps::core::Vec3 left, fps::core::Vec3 right, float epsilon = 1e-3f) {
    return close(left.x, right.x, epsilon) && close(left.y, right.y, epsilon) &&
           close(left.z, right.z, epsilon);
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-weapons-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        if (!std::filesystem::create_directory(path))
            throw std::runtime_error("could not create weapons fixture root");
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void write(const std::filesystem::path &path, const std::string &contents) {
    std::ofstream output(path, std::ios::binary);
    output << contents;
    if (!output)
        throw std::runtime_error("could not write fixture file");
}

fps::scene::Entity wall(std::uint64_t id, fps::core::Vec3 position, fps::core::Vec3 scale) {
    fps::scene::Entity entity;
    entity.id = id;
    entity.name = "wall" + std::to_string(id);
    entity.transform.position = position;
    entity.transform.scale = scale;
    entity.collider = {fps::scene::ColliderShape::Box, fps::scene::ColliderMotion::Static, true,
                       true, 0};
    return entity;
}

const fps::gameplay::ProjectileState &alive(const fps::gameplay::ProjectileSystem &system) {
    for (const auto &round : system.projectiles())
        if (round.alive)
            return round;
    throw std::runtime_error("expected an alive projectile");
}

// --- Asset round-trip and validation ------------------------------------------------------------

void assetFormats() {
    fps::scene::AmmoAsset ammo;
    ammo.name = "7.62x51mm";
    ammo.maxStack = 120;
    ammo.damageMultiplier = 1.4f;
    ammo.penetrationDepth = .12f;
    require(fps::scene::parseAmmo(fps::scene::serializeAmmo(ammo)) == ammo,
            ".fpsammo must round-trip");

    fps::scene::ProjectileAsset projectile;
    projectile.name = "Grenade";
    projectile.speed = 22;
    projectile.gravityScale = 1;
    projectile.lifetime = 4;
    projectile.bounces = 1;
    projectile.damage = 300;
    projectile.damageType = fps::scene::DamageType::Explosive;
    projectile.radialRadius = 5;
    projectile.radialFalloff = 1.2f;
    projectile.fuse = 2.5f;
    projectile.impactEffect = "fx/explosion.fpsfx";
    projectile.impactSound = "audio/cues/explosion.fpscue";
    require(fps::scene::parseProjectile(fps::scene::serializeProjectile(projectile)) == projectile,
            ".fpsprojectile must round-trip");

    fps::scene::ItemAsset item;
    item.name = "Rifle";
    item.maxStack = 1;
    item.weaponSlot = 2;
    item.equipSeconds = .45f;
    item.holsterSeconds = .2f;
    item.worldObject = "props/rifle-pickup.fpsobj";
    require(fps::scene::parseItem(fps::scene::serializeItem(item)) == item,
            ".fpsitem must round-trip");
    rejects([&] { (void)fps::scene::parseItem("fps-item 1\nmax-stack 0\n"); }, "max-stack");
    rejects([&] { (void)fps::scene::parseItem("fps-item 1\nweapon-slot 10\n"); }, "weapon-slot");
    item.worldObject = "../escape.fpsobj";
    require(!fps::scene::validate(item).empty(),
            ".fpsitem world objects must be project-relative .fpsobj references");
    item.worldObject = "props/rifle-pickup.fpsobj";
    require(fps::scene::validate(item).empty(), "valid .fpsitem must validate clean");
    require(fps::scene::references(item).size() == 1,
            ".fpsitem world objects must be reported as references");

    rejects([&] { (void)fps::scene::parseAmmo("fps-ammo 1\nmax-stack 0\n"); }, "max-stack");
    rejects([&] { (void)fps::scene::parseProjectile("fps-projectile 1\nspeed 0\n"); }, "speed");
    rejects([&] { (void)fps::scene::parseProjectile("fps-projectile 1\nname \"\"\n"); },
            "must not be empty");
}

// --- Weapon component migration (v9 -> v10) ------------------------------------------------------

void weaponComponentMigration() {
    TemporaryRoot root;
    fps::resources::ResourceManager resources(root.path);
    write(root.path / "rifle.fpsobj",
          "fps-game-object 9\nname \"Legacy Rifle\"\ncomponent weapon\nid \"legacy-rifle\"\n"
          "name \"Legacy Rifle\"\nfire-mode 0\ndamage 30\nfire-interval 0.12\nmagazine 24\n"
          "reserve 72\nreload-seconds 1.8\nrange 80\n"
          "endcomponent\n");
    const auto loaded = fps::scene::loadGameObjectBlueprint(resources, "rifle.fpsobj");
    const auto weapon = std::get<fps::scene::WeaponComponent>(loaded.components.front());
    require(weapon.weaponId == "legacy-rifle" && weapon.damage == 30 &&
                weapon.triggerMode == fps::scene::WeaponTriggerMode::Auto &&
                weapon.roundsPerMinute == 0 && weapon.ammoType.empty() &&
                weapon.projectile.empty() && weapon.tacticalReloadSeconds == 0 &&
                weapon.emptyReloadSeconds == 0 && weapon.spreadBase == 0 && weapon.recoilPitch == 0,
            "v9 weapon components must migrate to v10 with behavior-preserving defaults");
}

// --- Fire modes and cadence
// -----------------------------------------------------------------------

void fireModesAndTiming() {
    std::vector<fps::scene::Entity> empty;
    fps::physics::World world(empty);
    const auto tick = [&](fps::scene::WeaponComponent weapon, bool held, int ticks) {
        fps::gameplay::Combat combat(weapon, std::vector<float>{100.0f});
        int shots = 0;
        for (int tick = 0; tick < ticks; ++tick) {
            const auto events = combat.tick(world, {0, 0, 0}, {1, 0, 0}, held, false, 1.0f / 60.0f);
            shots += events.shots;
        }
        return shots;
    };

    fps::scene::WeaponComponent semi;
    semi.triggerMode = fps::scene::WeaponTriggerMode::Semi;
    semi.magazine = 100;
    semi.reserve = 0;
    require(tick(semi, true, 60) == 1, "semi-auto must fire once per held trigger");

    fps::scene::WeaponComponent burst;
    burst.triggerMode = fps::scene::WeaponTriggerMode::Burst;
    burst.burstCount = 3;
    burst.magazine = 100;
    burst.reserve = 0;
    require(tick(burst, true, 60) == 3, "burst mode must fire exactly the burst count");

    fps::scene::WeaponComponent autoWeapon;
    autoWeapon.triggerMode = fps::scene::WeaponTriggerMode::Auto;
    autoWeapon.roundsPerMinute = 600; // 10 rounds per second
    autoWeapon.magazine = 100;
    autoWeapon.reserve = 0;
    const int autoShots = tick(autoWeapon, true, 60);
    require(autoShots >= 9 && autoShots <= 11, "auto fire must honour rounds-per-minute cadence");
}

// --- Reload state machine
// -------------------------------------------------------------------------

void reloadStateMachine() {
    std::vector<fps::scene::Entity> empty;
    fps::physics::World world(empty);
    fps::scene::WeaponComponent weapon;
    weapon.magazine = 10;
    weapon.reserve = 100;
    weapon.tacticalReloadSeconds = 1.0f;
    weapon.emptyReloadSeconds = 2.0f;
    weapon.reloadCancelAllowed = true;

    fps::gameplay::Combat combat(weapon, std::vector<float>{100.0f});
    // Fire one round so a tactical (non-empty) reload is possible.
    combat.tick(world, {0, 0, 0}, {1, 0, 0}, true, false, 1.0f / 60.0f);
    combat.tick(world, {0, 0, 0}, {1, 0, 0}, false, false, 1.0f / 60.0f);
    combat.tick(world, {0, 0, 0}, {1, 0, 0}, false, true, 1.0f / 60.0f);
    require(combat.weapon().reloading && combat.weapon().tacticalReload &&
                close(combat.weapon().reloadRemaining, 1.0f),
            "a non-empty reload must use the tactical duration");
    // A fresh trigger pull cancels a tactical reload.
    combat.tick(world, {0, 0, 0}, {1, 0, 0}, true, false, 1.0f / 60.0f);
    require(!combat.weapon().reloading, "a fresh trigger pull must cancel a tactical reload");

    // An empty reload must not be cancellable and must use the empty duration.
    fps::scene::WeaponComponent emptyWeapon = weapon;
    emptyWeapon.magazine = 1;
    fps::gameplay::Combat emptyCombat(emptyWeapon, std::vector<float>{100.0f});
    emptyCombat.tick(world, {0, 0, 0}, {1, 0, 0}, true, false,
                     1.0f / 60.0f); // fires last round
    require(emptyCombat.weapon().reloading && !emptyCombat.weapon().tacticalReload &&
                close(emptyCombat.weapon().reloadRemaining, 2.0f),
            "an empty magazine must start an empty reload");
    emptyCombat.tick(world, {0, 0, 0}, {1, 0, 0}, false, false, 1.0f / 60.0f);
    emptyCombat.tick(world, {0, 0, 0}, {1, 0, 0}, true, false, 1.0f / 60.0f);
    require(emptyCombat.weapon().reloading,
            "an empty reload must not be cancelled by a trigger pull");
}

// --- Deterministic spread and recoil -------------------------------------------------------------

std::vector<fps::core::Vec3> shotDirections(fps::scene::WeaponComponent weapon, int shots) {
    std::vector<fps::scene::Entity> empty;
    fps::physics::World world(empty);
    fps::gameplay::Combat combat(weapon, std::vector<float>{100.0f});
    std::vector<fps::core::Vec3> directions;
    while (directions.size() < static_cast<std::size_t>(shots)) {
        const auto events = combat.tick(world, {0, 0, 0}, {1, 0, 0}, true, false, 1.0f / 60.0f);
        for (const auto &shot : events.shotEnds)
            directions.push_back(shot.direction);
    }
    return directions;
}

void recoilDeterminism() {
    fps::scene::WeaponComponent weapon;
    weapon.magazine = 100;
    weapon.reserve = 0;
    weapon.recoilPitch = .04f;
    weapon.recoilYaw = .02f;
    weapon.spreadBase = .01f;
    weapon.spreadBloomPerShot = .005f;

    const auto first = shotDirections(weapon, 6);
    const auto second = shotDirections(weapon, 6);
    require(first.size() == 6 && second.size() == 6, "hitscan must report every shot direction");
    for (std::size_t index = 0; index < first.size(); ++index)
        require(closeVec(first[index], second[index]),
                "spread and recoil must be deterministic across runs");
    require(!closeVec(first.front(), {1, 0, 0}),
            "a weapon with recoil must kick the aim away from the raw forward vector");
}

// --- Projectile ballistics, penetration, bounce, fuse --------------------------------------------

void projectileBallistics() {
    std::vector<fps::scene::Entity> empty;
    fps::physics::World world(empty);
    fps::gameplay::ProjectileSystem system(8);
    fps::scene::ProjectileAsset asset;
    asset.speed = 60;
    asset.gravityScale = 0;
    asset.lifetime = 10;

    system.spawn({0, 0, 0}, {1, 0, 0}, asset);
    std::vector<fps::gameplay::ProjectileEvent> events;
    for (int tick = 0; tick < 30; ++tick)
        system.advance(world, 1.0f / 60.0f, 9.81f, events);
    require(system.active() == 1 && close(alive(system).position.x, 30.0f, .1f),
            "a drag-free projectile must travel at constant speed");
    require(events.empty(), "an unexpired ballistic projectile must not emit events");

    system.reset();
    asset.gravityScale = 1;
    asset.speed = 0;
    asset.lifetime = 10;
    system.spawn({0, 0, 0}, {1, 0, 0}, asset);
    events.clear();
    for (int tick = 0; tick < 10; ++tick)
        system.advance(world, 1.0f / 60.0f, 9.81f, events);
    require(alive(system).velocity.y < 0, "gravity must accelerate a projectile downward");
}

void projectilePenetrationAndBounce() {
    std::vector<fps::scene::Entity> entities{
        wall(1, {5, 0, 0}, {.1f, 2, 2}), // thin penetrable wall
        wall(2, {12, 0, 0}, {.1f, 2, 2}) // solid bounce wall
    };
    fps::physics::World world(entities);

    fps::scene::ProjectileAsset penetrator;
    penetrator.speed = 8;
    penetrator.gravityScale = 0;
    penetrator.lifetime = 10;
    penetrator.penetrationDepth = .5f;
    fps::gameplay::ProjectileSystem system(8);
    system.spawn({0, 0, 0}, {1, 0, 0}, penetrator);
    std::vector<fps::gameplay::ProjectileEvent> events;
    for (int tick = 0; tick < 75 && system.active(); ++tick)
        system.advance(world, 1.0f / 60.0f, 9.81f, events);
    require(system.active() == 1 && alive(system).penetrated && alive(system).position.x > 5.05f,
            "a projectile with enough penetration depth must pass through a thin surface");

    system.reset();
    std::vector<fps::scene::Entity> bounceWorldEntities{wall(1, {5, 0, 0}, {.1f, 2, 2})};
    fps::physics::World bounceWorld(bounceWorldEntities);
    fps::scene::ProjectileAsset bouncer;
    bouncer.speed = 8;
    bouncer.gravityScale = 0;
    bouncer.lifetime = 10;
    bouncer.bounces = 1;
    system.spawn({0, 0, 0}, {1, 0, 0}, bouncer);
    events.clear();
    for (int tick = 0; tick < 160 && system.active(); ++tick)
        system.advance(bounceWorld, 1.0f / 60.0f, 9.81f, events);
    require(system.active() == 1 && alive(system).velocity.x < 0,
            "a projectile must bounce off a surface when bounces remain");
}

void projectileFuse() {
    std::vector<fps::scene::Entity> empty;
    fps::physics::World world(empty);
    fps::gameplay::ProjectileSystem system(8);
    fps::scene::ProjectileAsset asset;
    asset.speed = 0;
    asset.lifetime = 10;
    asset.fuse = .5f;
    asset.radialRadius = 4;
    system.spawn({0, 0, 0}, {1, 0, 0}, asset);
    std::vector<fps::gameplay::ProjectileEvent> events;
    for (int tick = 0; tick < 60; ++tick)
        system.advance(world, 1.0f / 60.0f, 9.81f, events);
    require(system.active() == 0 && events.size() == 1 &&
                events.front().kind == fps::gameplay::ProjectileEvent::Kind::Fuse &&
                events.front().radialRadius == 4,
            "a fused projectile must detonate once at the configured time");
}

// --- Generic damage application
// -------------------------------------------------------------------

void damageSystem() {
    using fps::gameplay::HealthTarget;
    std::vector<HealthTarget> pointTargets{{1, {0, 0, 0}, 100, 100, true},
                                           {2, {2, 0, 0}, 100, 100, true}};
    const auto point =
        fps::gameplay::applyPointDamage(pointTargets, 2, 120, fps::scene::DamageType::Bullet);
    require(point.size() == 1 && point.front().killed && !pointTargets[1].alive,
            "point damage must kill a target at or below zero health");

    std::vector<HealthTarget> radialTargets{
        {1, {0, 0, 0}, 100, 100, true},
        {2, {2, 0, 0}, 100, 100, true},
        {3, {10, 0, 0}, 100, 100, true},
    };
    const auto radial = fps::gameplay::applyRadialDamage(radialTargets, {0, 0, 0}, 4, 100,
                                                         fps::scene::DamageType::Explosive, 1);
    require(radial.size() == 2 && !radialTargets[0].alive && radialTargets[2].alive,
            "radial damage must affect only targets inside the radius");
    require(close(radialTargets[0].health, 0) && close(radialTargets[1].health, 50),
            "radial damage must fall off linearly when the exponent is 1");
}

void radialFalloff() {
    using fps::gameplay::radialDamage;
    require(close(radialDamage(100, 0, 10, 1), 100), "full damage at the blast centre");
    require(close(radialDamage(100, 5, 10, 1), 50), "linear falloff at half radius");
    require(close(radialDamage(100, 10, 10, 1), 0), "zero damage at the blast radius");
    require(close(radialDamage(100, 8, 10, 0), 100), "zero exponent keeps full damage in radius");
    require(close(radialDamage(100, 5, 10, 2), 25), "quadratic falloff at half radius");
}

void weaponLoadoutSwitching() {
    fps::scene::WeaponComponent rifle;
    rifle.magazine = 10;
    rifle.reserve = 20;
    fps::scene::WeaponComponent pistol;
    pistol.magazine = 6;
    pistol.reserve = 12;
    fps::gameplay::WeaponLoadoutEntry rifleEntry{{"rifle", "Rifle", 1, 1, .2f, .1f}, rifle, 1};
    fps::gameplay::WeaponLoadoutEntry pistolEntry{{"pistol", "Pistol", 1, 2, .3f, .2f}, pistol, 1};
    fps::gameplay::Player player(fps::gameplay::PlayerConfig{}, rifle);
    player.setWeaponLoadout({rifleEntry, pistolEntry});

    // Each frame gets a fresh input snapshot: presses last exactly one advance.
    const auto frame = [&](double seconds,
                           fps::core::InputAction pressed = fps::core::InputAction::Count,
                           bool fireHeld = false) {
        fps::core::InputState input;
        input.setFocused(true);
        if (pressed != fps::core::InputAction::Count)
            input.setAction(pressed, {true, true, false});
        if (fireHeld)
            input.setAction(fps::core::InputAction::Fire, {true, false, false});
        return player.advance(input, seconds);
    };

    // The fixed stepper caps substeps per call, so long waits advance in 1/60 s frames.
    const auto settle = [&](double seconds) {
        auto result = frame(1.0 / 60);
        for (int i = 1; i < static_cast<int>(std::ceil(seconds * 60 - 1e-6)); ++i)
            result = frame(1.0 / 60);
        return result;
    };

    auto state = settle(.25);
    require(state.equippedWeapon == "rifle" && state.weaponReady,
            "the starting weapon must be equipped after its equip time");
    state = frame(1.0 / 60, fps::core::InputAction::Fire, true);
    require(state.combat.shots == 1 && state.weapon.magazine == 9,
            "firing the rifle must spend its magazine");

    state = frame(1.0 / 60, fps::core::InputAction::WeaponSlot2);
    require(!state.weaponReady, "a switch must not be ready while holstering");
    state = frame(1.0 / 60, fps::core::InputAction::Count, true);
    require(state.combat.shots == 0,
            "holding fire during a holster must not fire the outgoing weapon");
    state = settle(.6);
    require(state.equippedWeapon == "pistol" && state.weaponReady && state.weapon.magazine == 6,
            "the pistol must be raised with its own full magazine");
    state = frame(1.0 / 60, fps::core::InputAction::Fire, true);
    require(state.combat.shots == 1 && state.weapon.magazine == 5,
            "the pistol must fire from its own magazine");

    frame(1.0 / 60, fps::core::InputAction::WeaponPrevious);
    state = settle(.6);
    require(state.equippedWeapon == "rifle" && state.weapon.magazine == 9,
            "switching back must restore the rifle's saved magazine");

    state = frame(1.0 / 60, fps::core::InputAction::WeaponSlot9);
    require(state.equippedWeapon == "rifle",
            "an empty weapon bucket must leave the current weapon equipped");

    state = frame(1.0 / 60, fps::core::InputAction::Reset);
    state = settle(.25);
    require(state.equippedWeapon == "rifle" && state.weapon.magazine == 10,
            "Reset must reinstall the loadout with full magazines");

    fps::gameplay::Player stock(fps::gameplay::PlayerConfig{}, rifle);
    fps::core::InputState idle;
    idle.setFocused(true);
    require(stock.advance(idle, 1.0 / 60).equippedWeapon.empty(),
            "a player without a loadout must report no equipped weapon");
    bool rejected = false;
    try {
        stock.setWeaponLoadout({});
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    require(rejected, "an empty loadout must be rejected");
    rejected = false;
    try {
        stock.setWeaponLoadout({rifleEntry, rifleEntry});
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    require(rejected, "duplicate loadout items must be rejected");
}

} // namespace

// --- Projectile wiring: arc preview, grenades, target damage (ADR 0064 part 3) ----------------

void throwArcPreviewPath() {
    std::vector<fps::scene::Entity> empty;
    fps::physics::World world(empty);
    fps::scene::ProjectileAsset asset;
    asset.speed = 10;
    asset.lifetime = 10;
    const auto path = fps::gameplay::throwArcPreview(world, {0, 1, 0}, {1, 0, 0}, asset, 9.81f,
                                                     1.0f, 1.0f / 20.0f);
    require(path.size() == 21 && closeVec(path.front(), {0, 1, 0}),
            "an arc preview must start at the origin and sample every step");
    require(close(path.back().x, 10.0f, .05f) && close(path.back().y, 1 - 4.905f, .3f),
            "an arc preview must follow gravity along the throw");

    // A wall the arc meets ends the path on its face.
    std::vector<fps::scene::Entity> walled{wall(1, {3, 1, 0}, {.1f, 4, 4})};
    fps::physics::World walledWorld(walled);
    const auto blocked = fps::gameplay::throwArcPreview(walledWorld, {0, 1, 0}, {1, 0, 0}, asset,
                                                        9.81f, 1.0f, 1.0f / 20.0f);
    require(blocked.size() >= 2 && close(blocked.back().x, 2.95f, .15f),
            "an arc preview must stop at the first surface it touches");
    require(
        fps::gameplay::throwArcPreview(world, {0, 1, 0}, {1, 0, 0}, asset, 9.81f, 0, .05f).size() ==
            1,
        "a non-positive preview window must return only the origin");
}

void combatTargetDamage() {
    fps::gameplay::TargetState near{1, 0, 0, true, {0, 0, 0}};
    near.maxHealth = 100;
    near.health = 100;
    fps::gameplay::TargetState far{2, 0, 0, true, {10, 0, 0}};
    far.maxHealth = 100;
    far.health = 100;
    fps::gameplay::Combat combat(fps::scene::WeaponComponent{}, {near, far});
    const auto point = combat.damageTargetPoint(1, 30, fps::scene::DamageType::Explosive);
    require(point.size() == 1 && point.front().damage == 30 && !point.front().killed &&
                close(combat.targets()[0].health, 70.0f, 1e-3f),
            "point damage must hit the named target only");
    const auto blast =
        combat.damageTargetRadial({0, 0, 0}, 4, 20, fps::scene::DamageType::Explosive, 1);
    require(blast.size() == 1 && blast.front().entity == 1 && blast.front().damage > 0 &&
                close(combat.targets()[1].health, 100.0f, 1e-3f),
            "radial damage must ignore targets outside the radius");
    const auto lethal = combat.damageTargetPoint(1, 500, fps::scene::DamageType::Bullet);
    require(lethal.size() == 1 && lethal.front().killed && !combat.targets()[0].alive,
            "lethal projectile damage must report the kill and clear the target");
}

void consumeRoundSpendsAmmoForThrows() {
    fps::scene::WeaponComponent grenade;
    grenade.fireMode = fps::scene::WeaponFireMode::Projectile;
    grenade.magazine = 1;
    grenade.reserve = 0;
    grenade.fireInterval = .5f;
    fps::gameplay::Combat combat(grenade,
                                 std::vector<fps::gameplay::TargetState>{{1, 100, 100, true}});
    const auto first = combat.consumeRound({0, 0, -1});
    require(first && combat.weapon().magazine == 0 && combat.weapon().cooldownRemaining > 0,
            "a throw must spend a round and start the cadence cooldown");
    require(!combat.consumeRound({0, 0, -1}), "a throw with no rounds left must be refused");
}

// --- Per-weapon feedback audio (ADR 0064) -----------------------------------------------------

bool hasCue(const std::vector<fps::gameplay::WeaponCue> &cues, fps::gameplay::WeaponCue::Kind kind,
            const std::string &cue) {
    return std::any_of(cues.begin(), cues.end(), [&](const fps::gameplay::WeaponCue &entry) {
        return entry.kind == kind && entry.cue == cue;
    });
}

void weaponSwitchAudioCues() {
    fps::scene::WeaponComponent rifle;
    rifle.magazine = 10;
    rifle.reserve = 20;
    rifle.equipSound = "audio/rifle-equip.fpscue";
    rifle.holsterSound = "audio/rifle-holster.fpscue";
    fps::scene::WeaponComponent pistol;
    pistol.magazine = 6;
    pistol.reserve = 12;
    pistol.equipSound = "audio/pistol-equip.fpscue";
    pistol.holsterSound = "audio/pistol-holster.fpscue";
    fps::gameplay::WeaponLoadoutEntry rifleEntry{{"rifle", "Rifle", 1, 1, .2f, .1f}, rifle, 1};
    fps::gameplay::WeaponLoadoutEntry pistolEntry{{"pistol", "Pistol", 1, 2, .3f, .2f}, pistol, 1};
    fps::gameplay::Player player(fps::gameplay::PlayerConfig{}, rifle);
    player.setWeaponLoadout({rifleEntry, pistolEntry});

    const auto frame = [&](double seconds, bool pressNext) {
        fps::core::InputState input;
        input.setFocused(true);
        if (pressNext)
            input.setAction(fps::core::InputAction::WeaponNext, {true, true, false});
        return player.advance(input, seconds);
    };
    frame(1.0 / 60, false);
    auto switching = frame(1.0 / 60, true);
    std::vector<fps::gameplay::WeaponCue> cues = switching.weaponCues;
    for (int i = 0; i < 120; ++i) {
        const auto next = frame(1.0 / 60, false);
        cues.insert(cues.end(), next.weaponCues.begin(), next.weaponCues.end());
    }
    using Kind = fps::gameplay::WeaponCue::Kind;
    require(hasCue(cues, Kind::Holster, "audio/rifle-holster.fpscue"),
            "lowering the rifle must request its holster cue");
    require(hasCue(cues, Kind::Equip, "audio/pistol-equip.fpscue"),
            "raising the pistol must request its equip cue");
}

void projectileImpactCueFromAsset() {
    std::vector<fps::scene::Entity> walled{wall(1, {1, 0, 0}, {.1f, 4, 4})};
    fps::physics::World world(walled);
    fps::gameplay::ProjectileSystem system(4);
    fps::scene::ProjectileAsset rocket;
    rocket.speed = 40;
    rocket.gravityScale = 0;
    rocket.lifetime = 10;
    rocket.impactSound = "audio/rocket-impact.fpscue";
    system.spawn({0, 0, 0}, {1, 0, 0}, rocket);
    std::vector<fps::gameplay::ProjectileEvent> events;
    system.advance(world, 1.0f / 20.0f, 9.81f, events);
    require(!events.empty() && events.front().impactSound == "audio/rocket-impact.fpscue",
            "a projectile impact must carry the round's impact cue");
}

void grenadeCookAndThrow() {
    fps::scene::ProjectileAsset grenadeAsset;
    grenadeAsset.name = "Frag";
    grenadeAsset.speed = 12;
    grenadeAsset.lifetime = 10;
    grenadeAsset.fuse = 2;
    grenadeAsset.radialRadius = 5;
    grenadeAsset.damage = 80;
    grenadeAsset.bounces = 0;
    auto content = std::make_shared<fps::gameplay::GameplayContent>();
    content->addProjectile("projectiles/frag.fpsprojectile", grenadeAsset);

    fps::scene::WeaponComponent weapon;
    weapon.fireMode = fps::scene::WeaponFireMode::Projectile;
    weapon.projectile = "projectiles/frag.fpsprojectile";
    weapon.triggerMode = fps::scene::WeaponTriggerMode::Semi;
    weapon.magazine = 2;
    weapon.reserve = 0;
    weapon.fireInterval = .2f;
    weapon.throwSound = "audio/throw.fpscue";

    std::vector<fps::scene::Entity> floor{wall(1, {0, -1, 0}, {40, 2, 40})};
    fps::gameplay::Player player(std::span<const fps::scene::Entity>(floor),
                                 fps::gameplay::PlayerConfig{}, weapon, {}, content);
    const auto frame = [&](double seconds, bool fireHeld) {
        fps::core::InputState input;
        input.setFocused(true);
        if (fireHeld)
            input.setAction(fps::core::InputAction::Fire, {true, false, false});
        return player.advance(input, seconds);
    };

    // Cook for half a second: the preview is live and no round is spent yet.
    fps::gameplay::PlayerFrame cooking;
    for (int i = 0; i < 30; ++i)
        cooking = frame(1.0 / 60, true);
    require(cooking.grenadeCooking && cooking.grenadeCookSeconds > .45f &&
                cooking.throwArc.size() > 2 && cooking.projectilePositions.empty() &&
                cooking.weapon.magazine == 2,
            "holding fire must cook a grenade with a throw preview and no round spent yet");

    // Release throws one round with the remaining fuse (2 s minus the cook time).
    const auto released = frame(1.0 / 60, false);
    require(
        hasCue(released.weaponCues, fps::gameplay::WeaponCue::Kind::Throw, "audio/throw.fpscue"),
        "throwing a grenade must request the weapon's throw cue");
    require(!released.grenadeCooking && released.weapon.magazine == 1 &&
                released.projectilePositions.size() == 1 && released.throwArc.empty(),
            "releasing fire must throw exactly one grenade and clear the preview");
    bool detonated = false;
    double detonationAt = 0;
    double elapsed = 0;
    for (int i = 0; i < 180 && !detonated; ++i) {
        elapsed += 1.0 / 60;
        const auto result = frame(1.0 / 60, false);
        for (const auto &event : result.projectileEvents)
            if (event.kind == fps::gameplay::ProjectileEvent::Kind::Fuse) {
                detonated = true;
                detonationAt = elapsed;
            }
    }
    require(detonated && detonationAt > 1.4 && detonationAt < 1.6,
            "the thrown grenade must detonate when the remaining fuse runs out");

    // A cook past the fuse throws with the minimal fuse so it goes off in hand.
    bool inHandBlast = false;
    for (int i = 0; i < 150; ++i)
        for (const auto &event : frame(1.0 / 60, true).projectileEvents)
            inHandBlast = inHandBlast || event.kind == fps::gameplay::ProjectileEvent::Kind::Fuse;
    for (int i = 0; i < 30 && !inHandBlast; ++i)
        for (const auto &event : frame(1.0 / 60, false).projectileEvents)
            inHandBlast = inHandBlast || event.kind == fps::gameplay::ProjectileEvent::Kind::Fuse;
    require(inHandBlast, "a cook that reaches the fuse must detonate almost immediately");
}

void projectileWallBounceDoesNotDetonateFusedRound() {
    std::vector<fps::scene::Entity> walled{wall(1, {1, 0, 0}, {.1f, 4, 4})};
    fps::physics::World world(walled);
    fps::gameplay::ProjectileSystem system(4);
    fps::scene::ProjectileAsset grenade;
    grenade.speed = 10;
    grenade.gravityScale = 0;
    grenade.lifetime = 10;
    grenade.fuse = 5;
    grenade.bounces = 2;
    grenade.radialRadius = 3;
    system.spawn({0, 0, 0}, {1, 0, 0}, grenade);
    std::vector<fps::gameplay::ProjectileEvent> events;
    for (int tick = 0; tick < 6; ++tick)
        system.advance(world, 1.0f / 60.0f, 9.81f, events);
    require(!events.empty() &&
                events.front().kind == fps::gameplay::ProjectileEvent::Kind::Impact &&
                events.front().fused,
            "a fused round must report wall contacts as fused impacts so it can bounce safely");
}

// --- Damage types (.fpsdamage) and typed damage paths (ADR 0064 part 2)
// ----------------------------

void damageTableAsset() {
    fps::scene::DamageTableAsset table;
    require(fps::scene::parseDamageTable(fps::scene::serializeDamageTable(table)) == table,
            "a default damage table must round-trip");
    table.targetScale[static_cast<std::size_t>(fps::scene::DamageType::Explosive)] = 2.5f;
    table.playerScale[static_cast<std::size_t>(fps::scene::DamageType::Melee)] = .25f;
    const auto text = fps::scene::serializeDamageTable(table);
    require(fps::scene::parseDamageTable(text) == table,
            "authored damage multipliers must round-trip exactly");
    require(
        fps::scene::parseDamageTable("fps-damage-table 1\ntarget explosive 2\n").targetScale[2] ==
            2.f,
        "a document may name only the multipliers it changes");
    rejects([] { (void)fps::scene::parseDamageTable("fps-damage-table 1\ntarget plasma 2\n"); },
            "unknown damage type");
    rejects([] { (void)fps::scene::parseDamageTable("fps-damage-table 1\ntarget bullet 11\n"); },
            "within 0..10");
    rejects([] { (void)fps::scene::parseDamageTable("fps-damage-table 1\ntarget bullet\n"); },
            "expects a damage type name");
    rejects([] { (void)fps::scene::parseDamageTable("fps-damage-table 2\n"); }, "fps-damage-table");
}

void combatTargetDamageScale() {
    fps::gameplay::TargetState target{1, 100, 100, true, {0, 0, 0}};
    fps::gameplay::Combat combat(fps::scene::WeaponComponent{},
                                 std::vector<fps::gameplay::TargetState>{target});
    combat.setTargetDamageScale({1, 1, 2, 1, 1});
    combat.damageTargetRadial({0, 0, 0}, 4, 10, fps::scene::DamageType::Explosive, 0);
    require(close(combat.targets()[0].health, 80.0f, 1e-3f),
            "an explosive type multiplier of 2 must double radial target damage");
    combat.reset();
    combat.damageTargetPoint(1, 10, fps::scene::DamageType::Bullet);
    require(close(combat.targets()[0].health, 90.0f, 1e-3f),
            "types without a multiplier keep their damage");
}

void playerTypedDamage() {
    auto content = std::make_shared<fps::gameplay::GameplayContent>();
    fps::scene::DamageTableAsset table;
    table.playerScale[static_cast<std::size_t>(fps::scene::DamageType::Melee)] = .5f;
    content->setDamageTable(table);

    std::vector<fps::scene::Entity> floor{wall(1, {0, -1, 0}, {40, 2, 40})};
    fps::gameplay::Player player(std::span<const fps::scene::Entity>(floor),
                                 fps::gameplay::PlayerConfig{}, fps::scene::WeaponComponent{}, {},
                                 content);
    require(close(player.incomingScale(fps::scene::DamageType::Melee), .5f, 1e-6f) &&
                close(player.incomingScale(fps::scene::DamageType::Bullet), 1.f, 1e-6f),
            "the player must expose its .fpsdamage incoming multiplier per type");
    player.applyDamage(10, fps::scene::DamageType::Melee);
    fps::core::InputState idle;
    idle.setFocused(true);
    require(player.advance(idle, 1.0 / 60).health == 95,
            "typed player damage must scale by the player multiplier before health drops");
    player.applyDamage(10);
    require(player.advance(idle, 1.0 / 60).health == 85,
            "untyped player damage keeps the bullet multiplier of 1");
}

// --- Pickups and presentation hooks (ADR 0064 part 3) -------------------------------------------

void pickupSystemRules() {
    fps::gameplay::PickupSystem pickups;
    const auto id = pickups.spawn("rifle", 1, {0, 0, 0}, 1.0f, .5f);
    require(id != 0 && pickups.actors().size() == 1, "a spawned pickup must be listed");
    require(pickups.collect({0, 0, 0}, .25f).empty(),
            "a pickup must not be collected while its delay runs");
    require(pickups.collect({5, 0, 0}, .5f).empty() && pickups.actors().size() == 1,
            "a pickup outside its radius must stay in the world");
    const auto taken = pickups.collect({0.5f, 0, 0}, 0);
    require(taken.size() == 1 && taken[0].itemId == "rifle" && pickups.actors().empty(),
            "a pickup within its radius once the delay ends must be collected once");
    rejects([&] { (void)pickups.spawn("", 1, {0, 0, 0}); }, "needs an item id");
    rejects([&] { (void)pickups.spawn("rifle", 0, {0, 0, 0}); }, "at least one item");
    rejects([&] { (void)pickups.spawn("rifle", 1, {0, 0, 0}, 0); }, "radius must be within");
    rejects([&] { (void)pickups.collect({0, 0, 0}, -1); }, "non-negative step");
}

void dropAndRecollectWeapon() {
    fps::scene::WeaponComponent rifle;
    rifle.magazine = 10;
    rifle.reserve = 20;
    fps::scene::WeaponComponent pistol;
    pistol.magazine = 6;
    pistol.reserve = 12;
    fps::gameplay::WeaponLoadoutEntry rifleEntry{{"rifle", "Rifle", 1, 1, .2f, .1f}, rifle, 1};
    fps::gameplay::WeaponLoadoutEntry pistolEntry{{"pistol", "Pistol", 1, 2, .3f, .2f}, pistol, 1};
    std::vector<fps::scene::Entity> floor{wall(1, {0, -1, 0}, {40, 2, 40})};
    fps::gameplay::Player player(std::span<const fps::scene::Entity>(floor),
                                 fps::gameplay::PlayerConfig{}, rifle, {}, nullptr);
    player.setWeaponLoadout({rifleEntry});

    const auto frame = [&](double seconds, bool pressNext = false) {
        fps::core::InputState input;
        input.setFocused(true);
        if (pressNext)
            input.setAction(fps::core::InputAction::WeaponNext, {true, true, false});
        return player.advance(input, seconds);
    };
    const auto settle = [&](double seconds) {
        fps::gameplay::PlayerFrame result = frame(1.0 / 60);
        for (int i = 1; i < static_cast<int>(std::ceil(seconds * 60 - 1e-6)); ++i)
            result = frame(1.0 / 60);
        return result;
    };
    const auto landed = settle(1.0);

    // Dropping the rifle leaves nothing in hand; the rifle lies at the feet for a moment.
    require(player.dropEquippedWeapon(), "dropping the equipped rifle must succeed");
    const auto dropped = frame(1.0 / 60);
    require(
        dropped.pickups.size() == 1 && dropped.pickups.front().itemId == "rifle" &&
            dropped.pickedUp.empty() && !dropped.weaponReady,
        "a dropped weapon must lie in the world, uncollected for its delay, with nothing in hand");
    fps::gameplay::PlayerFrame recollected;
    for (int i = 0; i < 90 && recollected.pickedUp.empty(); ++i)
        recollected = frame(1.0 / 60);
    require(recollected.pickedUp.size() == 1 && recollected.pickedUp.front() == "rifle",
            "walking away from the drop must not block collecting it back");
    require(recollected.pickups.empty(), "a collected pickup must leave the world");
    // With the hand empty, the collected weapon is raised straight away.
    const auto raised = settle(.5);
    require(raised.equippedWeapon == "rifle" && raised.weaponReady,
            "collecting a weapon with an empty hand must raise it");

    // A pistol placed at the feet is collected into the loadout without switching the rifle.
    player.spawnWeaponPickup(pistolEntry, landed.state.feet);
    const auto found = frame(1.0 / 60);
    require(found.pickedUp.size() == 1 && found.pickedUp.front() == "pistol" &&
                found.equippedWeapon == "rifle",
            "a second weapon must be collected without switching the weapon in hand");

    // The switch hooks expose the holster phase and its remaining time for animation.
    const auto pressed = frame(1.0 / 60, true);
    require(pressed.switchPhase == fps::gameplay::WeaponSwitchPhase::Holstering &&
                pressed.switchSecondsRemaining > 0,
            "a switch must expose the holster phase and seconds left for presentation");
    const auto after = settle(.6);
    require(after.switchPhase == fps::gameplay::WeaponSwitchPhase::Idle &&
                after.equippedWeapon == "pistol" && after.weaponReady,
            "after the switch the pistol is in hand and the phase returns to idle");
}

// --- Placed pickups survive Reset (ADR 0064 part 4)
// -----------------------------------------------

void placedPickupSurvivesReset() {
    fps::scene::WeaponComponent rifle;
    rifle.magazine = 10;
    rifle.reserve = 20;
    fps::scene::WeaponComponent pistol;
    pistol.magazine = 6;
    pistol.reserve = 12;
    fps::gameplay::WeaponLoadoutEntry rifleEntry{{"rifle", "Rifle", 1, 1, .2f, .1f}, rifle, 1};
    fps::gameplay::WeaponLoadoutEntry pistolEntry{{"pistol", "Pistol", 1, 2, .3f, .2f}, pistol, 1};
    std::vector<fps::scene::Entity> floor{wall(1, {0, -1, 0}, {40, 2, 40})};
    fps::gameplay::Player player(std::span<const fps::scene::Entity>(floor),
                                 fps::gameplay::PlayerConfig{}, rifle, {}, nullptr);
    player.setWeaponLoadout({rifleEntry});
    const auto frame = [&](double seconds, bool reset = false) {
        fps::core::InputState input;
        input.setFocused(true);
        if (reset)
            input.setAction(fps::core::InputAction::Reset, {true, true, false});
        return player.advance(input, seconds);
    };
    auto landed = frame(1.0 / 60);
    for (int i = 0; i < 60; ++i)
        landed = frame(1.0 / 60);
    player.spawnWeaponPickup(pistolEntry, landed.state.feet);
    const auto collected = frame(1.0 / 60);
    require(collected.pickedUp.size() == 1 && collected.pickups.empty(),
            "a placed weapon pickup must be collected on contact");
    const auto reset = frame(1.0 / 60, true);
    require(reset.pickups.size() == 1 && reset.pickups.front().itemId == "pistol",
            "a placed pickup must be back in the world after Reset");
}

// --- Graph event catalog (ADR 0064 part 4) -----------------------------------------------------

void graphEventCatalog() {
    bool damaged = false, defeated = false;
    for (const auto &event : fps::gameplay::gameplayGraphEvents()) {
        damaged = damaged || event.name == "OnDamaged";
        defeated = defeated || event.name == "OnDefeated";
    }
    require(damaged && defeated, "the graph event catalog must list OnDamaged and OnDefeated");
}

// --- Drop input binding (ADR 0064 part 4) ------------------------------------------------------

void dropInputAction() {
    fps::scene::WeaponComponent rifle;
    rifle.magazine = 10;
    rifle.reserve = 20;
    fps::gameplay::WeaponLoadoutEntry rifleEntry{{"rifle", "Rifle", 1, 1, .2f, .1f}, rifle, 1};
    std::vector<fps::scene::Entity> floor{wall(1, {0, -1, 0}, {40, 2, 40})};
    fps::gameplay::Player player(std::span<const fps::scene::Entity>(floor),
                                 fps::gameplay::PlayerConfig{}, rifle, {}, nullptr);
    player.setWeaponLoadout({rifleEntry});
    fps::core::InputState idle;
    idle.setFocused(true);
    player.advance(idle, 1.0 / 60);
    fps::core::InputState drop;
    drop.setFocused(true);
    drop.setAction(fps::core::InputAction::Drop, {true, true, false});
    const auto dropped = player.advance(drop, 1.0 / 60);
    require(dropped.pickups.size() == 1 && dropped.pickups.front().itemId == "rifle" &&
                !dropped.weaponReady,
            "the Drop action must put the equipped weapon on the floor");
}

int main() {
    try {
        assetFormats();
        weaponComponentMigration();
        fireModesAndTiming();
        reloadStateMachine();
        recoilDeterminism();
        projectileBallistics();
        projectilePenetrationAndBounce();
        projectileFuse();
        damageSystem();
        radialFalloff();
        weaponLoadoutSwitching();
        weaponSwitchAudioCues();
        projectileImpactCueFromAsset();
        throwArcPreviewPath();
        combatTargetDamage();
        consumeRoundSpendsAmmoForThrows();
        grenadeCookAndThrow();
        projectileWallBounceDoesNotDetonateFusedRound();
        damageTableAsset();
        combatTargetDamageScale();
        playerTypedDamage();
        pickupSystemRules();
        dropAndRecollectWeapon();
        placedPickupSurvivesReset();
        graphEventCatalog();
        dropInputAction();
        std::cout << "weapons and inventory core verified\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "weapons test failed: " << error.what() << '\n';
        return 1;
    }
}
