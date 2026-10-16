#include "engine/gameplay/damage.hpp"
#include "engine/gameplay/projectiles.hpp"
#include "engine/physics/world.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "gameplay/fps/combat.hpp"
#include "gameplay/fps/player.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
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
        std::cout << "weapons and inventory core verified\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "weapons test failed: " << error.what() << '\n';
        return 1;
    }
}
